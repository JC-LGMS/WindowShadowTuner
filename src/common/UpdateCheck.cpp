// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "UpdateCheck.h"

#include <windows.h>
#include <winhttp.h>

#include <string>
#include <vector>

namespace {

std::vector<int> ParseVersion(const std::wstring& version) {
    std::vector<int> parts;
    int value = 0;
    bool hasDigits = false;
    for (wchar_t c : version) {
        if (c >= L'0' && c <= L'9') {
            value = value * 10 + static_cast<int>(c - L'0');
            hasDigits = true;
        } else if (c == L'.') {
            parts.push_back(hasDigits ? value : 0);
            value = 0;
            hasDigits = false;
        } else {
            break;
        }
    }
    parts.push_back(hasDigits ? value : 0);
    return parts;
}

bool ExtractTagImpl(const std::string& body, std::wstring& version) {
    const std::string marker = "\"tag_name\"";
    const size_t markerPos = body.find(marker);
    if (markerPos == std::string::npos) {
        return false;
    }
    const size_t colon = body.find(':', markerPos + marker.size());
    if (colon == std::string::npos) {
        return false;
    }
    const size_t quote = body.find('"', colon + 1);
    if (quote == std::string::npos) {
        return false;
    }
    const size_t end = body.find('"', quote + 1);
    if (end == std::string::npos || end == quote + 1) {
        return false;
    }
    size_t begin = quote + 1;
    if (body[begin] == 'v' || body[begin] == 'V') {
        ++begin;
    }
    if (begin >= end) {
        return false;
    }
    version.clear();
    for (size_t i = begin; i < end; ++i) {
        const char c = body[i];
        if (c == '.') {
            version.push_back(L'.');
        } else if (c >= '0' && c <= '9') {
            version.push_back(static_cast<wchar_t>(c));
        } else {
            return false;
        }
    }
    return !version.empty() && version.back() != L'.' && version.front() != L'.';
}

}  // namespace

bool ExtractReleaseTag(const std::string& body, std::wstring& version) {
    return ExtractTagImpl(body, version);
}

bool CheckForUpdate(const wchar_t* appName, const wchar_t* repo,
                    std::wstring& latestVersion, std::wstring& error) {
    latestVersion.clear();
    error.clear();
    if (!appName || !repo) {
        error = L"invalid arguments";
        return false;
    }
    HINTERNET session = WinHttpOpen(
        appName, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error = L"network error";
        return false;
    }
    WinHttpSetTimeouts(session, 5000, 5000, 10000, 10000);
    HINTERNET connect = WinHttpConnect(session, L"api.github.com",
                                       INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = nullptr;
    const std::wstring path =
        std::wstring(L"/repos/JC-LGMS/") + repo + L"/releases/latest";
    if (connect) {
        request = WinHttpOpenRequest(
            connect, L"GET", path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE);
    }
    const std::wstring headers =
        std::wstring(L"User-Agent: ") + appName +
        L"\r\nAccept: application/vnd.github+json\r\n";
    bool ok = false;
    if (request &&
        WinHttpAddRequestHeaders(
            request, headers.c_str(), static_cast<DWORD>(-1L),
            WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE) &&
        WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (WinHttpQueryHeaders(
                request,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                WINHTTP_NO_HEADER_INDEX) &&
            status == 200) {
            std::string body;
            DWORD available = 0;
            while (WinHttpQueryDataAvailable(request, &available) &&
                   available > 0) {
                if (body.size() + available > (1u << 20)) {
                    break;
                }
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), available, &read) ||
                    read == 0) {
                    break;
                }
                chunk.resize(read);
                body += chunk;
            }
            if (ExtractReleaseTag(body, latestVersion)) {
                ok = true;
            } else {
                error = L"invalid response";
            }
        } else {
            error = L"HTTP " + std::to_wstring(status);
        }
    } else {
        error = L"network error";
    }
    if (request) {
        WinHttpCloseHandle(request);
    }
    if (connect) {
        WinHttpCloseHandle(connect);
    }
    WinHttpCloseHandle(session);
    return ok;
}

bool IsNewerVersion(const std::wstring& candidate,
                    const std::wstring& current) {
    const std::vector<int> a = ParseVersion(candidate);
    const std::vector<int> b = ParseVersion(current);
    const size_t count = a.size() > b.size() ? a.size() : b.size();
    for (size_t i = 0; i < count; ++i) {
        const int av = i < a.size() ? a[i] : 0;
        const int bv = i < b.size() ? b[i] : 0;
        if (av != bv) {
            return av > bv;
        }
    }
    // Meme version numerique : une version finale (sans suffixe) est plus
    // recente qu'une version -dev/-dirty.
    const bool aSuffix = candidate.find_first_not_of(L"0123456789.") != std::wstring::npos;
    const bool bSuffix = current.find_first_not_of(L"0123456789.") != std::wstring::npos;
    return !aSuffix && bSuffix;
}