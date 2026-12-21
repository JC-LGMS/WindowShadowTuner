// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// tools\resolve-symbol.cpp — retrouve la RVA d'un symbole public dans un PDB
// (téléchargé depuis le serveur de symboles Microsoft) et imprime ce qu'il
// faut pour mettre à jour les constantes du payload : horodatage et taille
// d'image de la DLL, clé PDB, RVA et premiers octets (prologue).
//
// Compilation et usage : voir README.md, section « Mettre à jour après une
// mise à jour Windows ».

#include <windows.h>
#include <dbghelp.h>
#include <fcntl.h>
#include <io.h>

#include <cstdio>
#include <cwchar>
#include <string>

namespace {

DWORD RvaToFileOffset(const BYTE* file, size_t size, DWORD rva) {
    if (size < sizeof(IMAGE_DOS_HEADER)) {
        return 0;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
        size < static_cast<size_t>(dos->e_lfanew) +
                   sizeof(IMAGE_NT_HEADERS64)) {
        return 0;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        file + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
        const DWORD span =
            (section->Misc.VirtualSize > section->SizeOfRawData)
                ? section->Misc.VirtualSize
                : section->SizeOfRawData;
        if (rva >= section->VirtualAddress &&
            rva < section->VirtualAddress + span) {
            return rva - section->VirtualAddress + section->PointerToRawData;
        }
    }
    return 0;
}

void PrintPrologue(const BYTE* file, size_t size, DWORD rva) {
    const DWORD offset = RvaToFileOffset(file, size, rva);
    if (!offset || offset + 24 > size) {
        wprintf(L"  (octets illisibles dans le fichier)\n");
        return;
    }
    wprintf(L"  prologue (24 octets) :");
    for (int i = 0; i < 24; i++) {
        if (i == 8) {
            wprintf(L"\n                        ");
        }
        wprintf(L" 0x%02X,", file[offset + i]);
    }
    wprintf(L"\n");
}

struct MatchContext {
    DWORD64 base = 0;
    const BYTE* bytes = nullptr;
    size_t size = 0;
    int shown = 0;
};

BOOL CALLBACK OnSymbol(PSYMBOL_INFOW symbol, ULONG, PVOID context) {
    auto* ctx = static_cast<MatchContext*>(context);
    const DWORD rva =
        static_cast<DWORD>(symbol->Address - ctx->base);
    wprintf(L"  RVA 0x%lX  %s\n", rva, symbol->Name);
    PrintPrologue(ctx->bytes, ctx->size, rva);
    ctx->shown++;
    return TRUE;
}

void PrintPdbInfo(const BYTE* file, size_t size, const IMAGE_NT_HEADERS64* nt) {
    if (nt->OptionalHeader.NumberOfRvaAndSizes <=
        IMAGE_DIRECTORY_ENTRY_DEBUG) {
        return;
    }
    const IMAGE_DATA_DIRECTORY& dir =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const DWORD offset = RvaToFileOffset(file, size, dir.VirtualAddress);
    if (!offset || offset + dir.Size > size) {
        return;
    }
    const IMAGE_DEBUG_DIRECTORY* debug =
        reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(file + offset);
    const DWORD count = dir.Size / sizeof(IMAGE_DEBUG_DIRECTORY);
    for (DWORD i = 0; i < count; i++, debug++) {
        if (debug->Type != IMAGE_DEBUG_TYPE_CODEVIEW) {
            continue;
        }
        const DWORD dataOffset =
            RvaToFileOffset(file, size, debug->AddressOfRawData);
        if (!dataOffset || dataOffset + debug->SizeOfData > size ||
            debug->SizeOfData < 24) {
            continue;
        }
        const BYTE* data = file + dataOffset;
        if (memcmp(data, "RSDS", 4) != 0) {
            continue;
        }
        const BYTE* guid = data + 4;
        const DWORD age = *reinterpret_cast<const DWORD*>(data + 20);
        const char* rawName = reinterpret_cast<const char*>(data + 24);
        wchar_t pdbName[260] = L"";
        MultiByteToWideChar(CP_ACP, 0, rawName,
                            static_cast<int>(
                                strnlen(rawName, debug->SizeOfData - 24)),
                            pdbName, ARRAYSIZE(pdbName) - 1);

        // Clé du magasin de symboles : GUID sans tirets + âge en hexadécimal.
        wchar_t key[64];
        _snwprintf_s(
            key, ARRAYSIZE(key), _TRUNCATE,
            L"%08X%04X%04X%02X%02X%02X%02X%02X%02X%02X%02X%X",
            *reinterpret_cast<const DWORD*>(guid),
            *reinterpret_cast<const WORD*>(guid + 4),
            *reinterpret_cast<const WORD*>(guid + 6), guid[8], guid[9],
            guid[10], guid[11], guid[12], guid[13], guid[14], guid[15], age);
        wprintf(L"PDB               : %s (clé %s)\n", pdbName, key);
        wprintf(L"URL serveur       : https://msdl.microsoft.com/download/"
                L"symbols/%s/%s/%s\n",
                pdbName, key, pdbName);
        return;
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    if (argc < 4) {
        wprintf(L"Usage : resolve-symbol.exe <dll> <dossier_symboles> "
                L"<mot-clé du symbole>\n");
        wprintf(L"Ex.   : resolve-symbol.exe C:\\Windows\\System32\\uDWM.dll "
                L"C:\\symboles GetShadowParameters\n");
        return 2;
    }

    const wchar_t* dllPath = argv[1];
    const wchar_t* symbolDir = argv[2];
    const std::wstring needle = std::wstring(L"*") + argv[3] + L"*";

    HANDLE fileHandle =
        CreateFileW(dllPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    nullptr, OPEN_EXISTING, 0, nullptr);
    if (fileHandle == INVALID_HANDLE_VALUE) {
        wprintf(L"Ouverture impossible : %s (erreur %lu)\n", dllPath,
                GetLastError());
        return 1;
    }
    const DWORD fileSize = GetFileSize(fileHandle, nullptr);
    std::string file(fileSize > 0 ? fileSize : 0, '\0');
    DWORD read = 0;
    if (!file.empty()) {
        ReadFile(fileHandle, &file[0], fileSize, &read, nullptr);
    }
    CloseHandle(fileHandle);

    const auto* bytes = reinterpret_cast<const BYTE*>(file.data());
    if (file.size() < sizeof(IMAGE_DOS_HEADER)) {
        wprintf(L"Fichier trop petit.\n");
        return 1;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes);
    if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) >
        file.size()) {
        wprintf(L"En-tête PE invalide.\n");
        return 1;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        bytes + dos->e_lfanew);
    wprintf(L"Horodatage PE     : 0x%08lX\n", nt->FileHeader.TimeDateStamp);
    wprintf(L"SizeOfImage       : 0x%lX\n",
            static_cast<unsigned long>(nt->OptionalHeader.SizeOfImage));
    PrintPdbInfo(bytes, file.size(), nt);

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    HANDLE process = GetCurrentProcess();
    if (!SymInitializeW(process, symbolDir, FALSE)) {
        wprintf(L"SymInitializeW : erreur %lu\n", GetLastError());
        return 1;
    }
    const DWORD64 base = SymLoadModuleExW(process, nullptr, dllPath, nullptr,
                                          0, 0, nullptr, 0);
    if (!base) {
        wprintf(L"SymLoadModuleExW : erreur %lu (PDB absent de %s ?)\n",
                GetLastError(), symbolDir);
        SymCleanup(process);
        return 1;
    }
    wprintf(L"Base de chargement: 0x%llX\n",
            static_cast<unsigned long long>(base));

    wprintf(L"Symboles correspondant à « %s » :\n", argv[3]);
    MatchContext context;
    context.base = base;
    context.bytes = bytes;
    context.size = file.size();
    if (!SymEnumSymbolsW(process, base, needle.c_str(), OnSymbol, &context) ||
        context.shown == 0) {
        wprintf(L"  aucun symbole trouvé\n");
    }
    SymCleanup(process);
    return context.shown == 0 ? 1 : 0;
}
