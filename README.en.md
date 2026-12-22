[Français](README.md) | **English**

# WindowShadowTuner

Tunes the **size/blur** and **intensity** of Windows' native window shadows,
without third-party tools like Windhawk: a CLI (`WindowShadowTuner.exe`), a
native graphical interface (`WindowShadowTunerGui.exe`) and a small payload
injected into `dwm.exe` (`WindowShadowTunerPayload.dll`).

Windows only offers a single global switch "Show shadows under windows"
(Performance Options). Fine shadow tuning is computed in `uDWM.dll` by
`CWindowBorder::GetShadowParameters`; the payload hooks that function and
scales its outputs. Same principle as HaVeN80's Windhawk mod "Windows Shadows
Tuner", but all the code is here and the tool does not depend on any external
software.

## Features

- Shadow intensity: **0 to 300%** (100% = Windows' original shadow,
  50% = subtler, 0% = invisible).
- Shadow size and blur: **0 to 150%** (100% = original; at 0%, the radii are
  zero and the shadow is no longer drawn).
- Disabling (`off`): immediately restores the original shadows.
- **Reset** (`reset` or **Reset** button): sets intensity and size/blur back
  to 100% (original shadow) without changing the enabled/disabled state.
- Setting applied to already open windows (internal toggle of the system
  setting, without writing to the profile).
- **Native Win32/GDI+ graphical interface** following the principles of
  BacklightSync / SoundIconHider: rounded cards, owner-drawn switch and step
  buttons, `Auto` / `Light` / `Dark` theme with Windows accent colour and
  matching title bar, per-monitor DPI adaptation, remembered window position
  (`GuiX`/`GuiY`), single instance, keyboard navigation (Tab, Space/Enter),
  per-user settings in `HKCU`.
- **Start with Windows** (optional): scheduled task `WindowShadowTuner`
  that runs `WindowShadowTuner.exe resume` at sign-in with the highest
  privileges (no UAC prompt, even on battery) to re-inject the payload into
  the new `dwm.exe` — only if the saved setting is enabled. The executable and
  DLL are copied to a protected folder (`%ProgramData%\WindowShadowTuner\task`,
  writable only by administrators) so the task never runs a user-modifiable
  file. No service, no resident process; no existing Windows setting is
  permanently modified.
- **Hot payload update**: if `bin\WindowShadowTunerPayload.dll` differs from
  the copy loaded in `dwm.exe`, `status` reports it, `on`/`apply` warn and the
  interface shows "Reload needed"; `WindowShadowTuner.exe reload`
  (administrator) restarts `dwm.exe` then re-injects the new DLL.
- **Opt-in update check**: "Check for updates" button in the About panel or
  `update-check` command (GitHub Releases API via WinHTTP, timeouts and size
  limit; no automatic call, no download or execution).

## Download

Released versions are available in the
[GitHub releases](https://github.com/JC-LGMS/WindowShadowTuner/releases)
(`WindowShadowTuner-vX.Y.Z.zip` archive with the executables, the payload
DLL, the license and the documentation). A push to `main` touching `src/`,
`build.cmd`, `tests/`, `tools/` or the workflow triggers the build and tests;
the next patch release `vX.Y.Z` is published only when `src/` or `build.cmd`
changed.

## Usage

### Graphical interface

```powershell
cd bin
.\WindowShadowTunerGui.exe
```

- **Window shadows**: the switch enables/disables the setting.
  - Payload already loaded in `dwm.exe`: enabling and disabling are
    immediate, **without elevation**.
  - Payload absent (Windows startup, DWM restart): enabling saves the setting
    then launches `WindowShadowTuner.exe on` elevated (UAC prompt); this is
    the only path that can inject into `dwm.exe`. Declining the UAC prompt
    cancels enabling (the switch returns to off).
  - Payload refused (unknown uDWM): the window shows the refusal reason.
- **Intensity** (0 to 300%) and **Size and blur** (0 to 150%): − / + buttons,
  step of 5, applied live to the payload when it is active.
- **Reset** (footer): sets intensity and size/blur back to 100% (original
  shadow) without changing the enabled/disabled state; applied live if the
  payload is ready, without UAC.
- **Theme**: `Auto` (follows Windows), `Light`, `Dark` — remembered in
  `GuiTheme`, with the Windows accent colour.
- **Language**: `Auto` (follows the Windows display language), `FR`, `EN` —
  remembered in `Language` (0 auto, 1 French, 2 English). The change is
  immediate in the interface (title, cards, labels, accessibility names,
  error messages) and the CLI follows the same setting; a change made
  by `WindowShadowTuner.exe language` while the window is open is picked up
  on the next second.
- **Start with Windows**: the switch installs/removes the scheduled task by
  launching `WindowShadowTuner.exe autostart on|off` elevated (UAC prompt on
  change). `autostart on` copies the executable and its DLL to
  `%ProgramData%\WindowShadowTuner\task` (protected folder) and the task runs
  that copy; re-run `autostart on` after an update to refresh the copy. When
  enabled, the task reapplies the saved setting at each sign-in, without UAC;
  if the setting is disabled at logon time, it does nothing. The state is
  re-read when the window is activated and every 10 s from the task XML
  (without launching a process): a disabled task or one pointing to another
  path is not counted as active; re-enabling the switch registers it again.
- **Status card**: setting active/inactive, intensity, size and blur, state
  of the payload in `dwm.exe` (`Absent`, `Starting`, `Hooks installed`,
  `Refused`, `Reload needed` if `bin\WindowShadowTunerPayload.dll` differs
  from the loaded copy), setting applied yes/no, supported `uDWM` version.
- **Window footer**: **About** button (modal panel harmonised with
  KeyBacklight Sync and TraySlim: name, version, description,
  GPL-3.0-or-later license, copyright, clickable link to the GitHub
  repository and to the release when a newer version is found, credits,
  update status, "Check for updates" button greyed out while checking and
  accented **Close** button, 480 × 470 window), panel usable with the keyboard
  (Tab/Shift+Tab between links and buttons, Enter/Space to activate, Esc to
  close, visible focus ring, initial focus on **Close**), **Reset** button on
  the right and centred version number (`vX.Y.Z`).
- Closing the window quits the interface; the payload keeps tuning the
  shadows in `dwm.exe`. Running the interface a second time brings the
  existing window to the foreground. Changes made by the CLI while the
  interface is open are picked up on the next second.

### Command line

```powershell
cd bin

.\WindowShadowTuner.exe status
.\WindowShadowTuner.exe status --json             # same state as JSON (stable English keys)
.\WindowShadowTuner.exe apply --size 120            # size/blur to 120%, intensity unchanged
.\WindowShadowTuner.exe apply --intensity 80        # intensity to 80%
.\WindowShadowTuner.exe apply --size 110 --intensity=90
.\WindowShadowTuner.exe reset                       # intensity and size/blur to 100% (state unchanged)
.\WindowShadowTuner.exe on                          # reapplies the saved setting
.\WindowShadowTuner.exe off                         # restores the original shadows
.\WindowShadowTuner.exe resume                      # reapplies the setting if enabled, without changing it (sign-in task)
.\WindowShadowTuner.exe autostart on                # installs the sign-in scheduled task (administrator)
.\WindowShadowTuner.exe autostart off               # removes the scheduled task (administrator)
.\WindowShadowTuner.exe autostart status            # scheduled task state
.\WindowShadowTuner.exe language                    # current language and effective language
.\WindowShadowTuner.exe language auto               # follows the Windows display language
.\WindowShadowTuner.exe language fr                 # forces French (UI + CLI)
.\WindowShadowTuner.exe language en                 # forces English (UI + CLI)
.\WindowShadowTuner.exe theme                       # interface theme (auto/light/dark)
.\WindowShadowTuner.exe theme dark                  # forces the dark theme (or light, auto)
.\WindowShadowTuner.exe version                     # version (alias: --version, -v)
.\WindowShadowTuner.exe about                       # application information
.\WindowShadowTuner.exe update-check                # checks whether a new version is published (opt-in, network)
.\WindowShadowTuner.exe reload                      # replaces the loaded payload with the version from bin\ (restarts dwm.exe; administrator)
.\WindowShadowTuner.exe selfcheck                   # CLI self-check (without dwm.exe or registry)
.\WindowShadowTuner.exe help                        # help (also --help, -h, /?)
```

- The language (0 auto, 1 French, 2 English) is stored in
  `HKCU\Software\WindowShadowTuner\Language` (default: auto). In auto mode,
  the language is French if the Windows display language is French, English
  otherwise. `language` with no argument displays the mode and the effective
  language; the CLI output (including `help`, errors, `status`, `autostart`)
  follows the current language.
- The interface theme (0 auto, 1 light, 2 dark) is stored in
  `HKCU\Software\WindowShadowTuner\GuiTheme`; `theme` with no argument
  displays it, `theme auto|light|dark|status` (or `clair`/`sombre`) sets it.
  An open interface picks it up within 10 s at most (or on next activation).
- **Version from Git tags**: `build.cmd` calls `tools\version.ps1`, which
  generates `build\Version.generated.h` from `vX.Y.Z` tags (in CI, from
  `APP_VERSION` computed from the latest tag; locally, latest tag with a
  `-dev`/`-dirty` suffix if HEAD is not exactly on a tag). No number to edit
  and no version file to commit. It is displayed in the interface footer, in
  the About panel, in `status`, `version`, `about` and in the Windows
  properties of the executables (`FileVersion`/`ProductVersion`, `.rc`
  resource). A shallow clone must contain the full history
  (`fetch-depth: 0`) for an exact number. CI (`.github\workflows\release.yml`):
  push to `main` touching `src/**` or `build.cmd` (and manual run) → build,
  self-checks, smoke test, next patch tag `vX.Y.Z` and release (binaries,
  payload, README and CHANGELOG FR/EN, `LICENSE`, `SHA256SUMS.txt`, portable
  zip) once the binary version is verified equal to the tag; pull requests
  run build and tests without a release; actions pinned by SHA and Dependabot
  active. A push to `main` touching `tests/`, `tools/` or the workflow also
  runs build and tests, but does not create a release when `src/` and
  `build.cmd` are unchanged.
- `update-check` is strictly opt-in: WinHTTP call only on explicit request
  (CLI or button), timeouts, size limit, no automatic download; code 0 if up
  to date or a newer version is found, 1 on network/HTTP error (for example
  a repository with no published release).
- Settings (`Enabled`, `Intensity`, `Size`) are stored in
  `HKCU\Software\WindowShadowTuner`. `apply` enables the setting; `apply`
  with no option is equivalent to `on`.
- `reset` sets `Intensity` and `Size` back to 100% (original shadow) without
  changing `Enabled`: if enabled, the setting is reapplied (same path as
  `apply`, so UAC only when the payload is absent); if disabled, only the
  default values are saved, without UAC.
- `status --json` writes a JSON object (UTF-8) with stable English keys:
  `version`, `enabled`, `intensity`, `size`, `autostart`
  (`enabled`/`disabled`/`stale`/`absent`), `udwmVersion` and `payload`
  (`present`, `state` among `absent`/`initializing`/`refused`/`ready`, then
  `message`, `outdated`, `applied`, `appliedEnabled`, `appliedIntensity`,
  `appliedSize`, `requestSeq`, `appliedSeq`, `pending` when the payload is
  ready). Exit code remains 0; an unknown option returns 2.
- **Injecting into `dwm.exe` requires administrator rights**
  (`SeDebugPrivilege`). For the first `on`/`apply`, open a "Run as
  administrator" terminal. If elevation is missing, the setting is saved but
  not applied (explicit message, exit code 1).
- Once the payload is loaded, `status`, `apply`, `on` and `off` work
  **without elevation** as long as `dwm.exe` is running.
- The payload stays loaded in `dwm.exe` until its next start (Windows
  restart, session change or DWM crash). To have it re-injected automatically
  at each sign-in, enable `autostart on` (or the interface's "Start with
  Windows" switch): the scheduled task `WindowShadowTuner` runs
  `WindowShadowTuner.exe resume` from the protected copy at logon with the
  highest privileges, without a UAC prompt, and only if `Enabled=1`. Without
  this task, run `on`/`apply` again as administrator or reopen the interface
  and re-enable (UAC prompt). `resume` is the command used by the task: it
  reapplies the saved setting without changing it and does nothing if
  `Enabled=0`.
- `on` and `apply` never replace a DLL already loaded in `dwm.exe`: if
  `bin\WindowShadowTunerPayload.dll` differs from the loaded copy (placed in
  `%ProgramData%\WindowShadowTuner`), they display a warning and `reload`
  (administrator) restarts `dwm.exe` then re-injects the new version. Without
  `reload`, a new DLL is only taken into account at the next DWM or Windows
  startup.
- `autostart status` distinguishes an absent, enabled, disabled or stale task
  (action path different from
  `%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe`).

`status` displays the saved setting, the detailed state of the start-with-
Windows task, the payload state (absent, starting, hooks installed, refused),
any outdated binary, and where applicable the request not yet applied.

## How it works

1. The CLI creates a session shared memory section
   (`Local\WindowShadowTunerShared`), an auto-reset event
   (`Local\WindowShadowTunerEvent`) and a publish mutex
   (`Local\WindowShadowTunerRequest`), all with an `Everyone` DACL because
   `dwm.exe` runs in the `DWM-1` account, not ours. Any publication (CLI or
   interface) takes the mutex, writes the request (`enabled`, `intensity`,
   `size`), increments a sequence number, signals the event then waits for
   `appliedSeq >= seq`: two concurrent publications are serialized and the
   most recent wins.
2. If no payload is alive, the CLI elevates, enables `SeDebugPrivilege`,
   finds the session's `dwm.exe`, copies the payload to
   `%ProgramData%\WindowShadowTuner\WindowShadowTunerPayload.dll` then injects
   it there via `CreateRemoteThread` + `LoadLibraryW`. The copy is necessary
   because `dwm.exe` runs in the `DWM-1` account, which has no access to
   personal folders (e.g. `C:\Perso`); this drop folder grants read access to
   `Everyone` and write access only to administrators and `SYSTEM`. If it
   already exists, its owner must be Administrators, SYSTEM or the current
   user, and it must not be a link or junction; otherwise the drop fails
   (error 5).
3. The payload loads `uDWM.dll`, checks that the build matches exactly
   (timestamp, `SizeOfImage`, prologues of both functions) then installs two
   MinHook hooks:
   - `CWindowBorder::GetShadowParameters`: multiplies `radius1`/`radius2` by
     the size scale and `alpha1`/`alpha2` by the intensity scale (clamped
     to 1);
   - `CWindowBorder::CCachedBorderBrush::GetBorderBrush`: DWM caches border
     brushes per radius, DPI, colour and styles, without including the shadow
     parameters. To prevent an already cached brush (notably for dark title
     bars) from being served again with old values, the hook slips into the
     colour's mantissa bits a 16-bit key specific to the setting (negligible
     visual difference). Each setting thus has its own cache entry; at
     100%/100% or disabled, the key is zero and the original colour is passed
     through unchanged.
4. To apply the setting to existing windows, the calling process (CLI,
   interface or self-test), after the payload acknowledges, toggles
   `SPI_SETDROPSHADOW` (FALSE then TRUE after 300 ms, without `fWinIni`,
   hence without writing to the profile) if `refreshSeq` has changed: DWM
   rebuilds its shadows and requests its brushes again, which fall back on the
   current setting's key. The toggle is not done in `dwm.exe`: a `reload` or a
   DWM crash can therefore no longer leave "Show shadows under windows"
   disabled.
5. The payload answers in the section (ready state, applied sequence, message
   or refusal reason). Between two settings it sleeps (`WaitForSingleObject`
   on the event): no periodic wake-up in `dwm.exe`. On each wake-up it applies
   the scales, increments `refreshSeq` if the effective values change, then
   publishes `appliedSeq`. Each publication (setting and `appliedSeq`) is
   atomic (a single 64-bit value for `enabled`/intensity/size), so no torn
   read between CLI and interface. Fallback if the event is absent: polling
   every 100 ms.
6. `off` sets `enabled = 0`: the hook lets the original values through, the
   cache key becomes zero again and DWM rebuilds the normal shadows. The
   hooks stay in place until DWM restarts, with no effect.
7. The graphical interface reads the same HKCU values and opens the section
   read/write: when the payload is ready (`ready = 1`), it publishes requests
   directly (switch, −/+, disabling) without elevation. If the section is
   absent, the only action that creates one is injection: the interface saves
   `Enabled=1` then runs the CLI `on` via `ShellExecuteEx` (`runas`), waits
   for it to finish and re-reads the state; if the CLI fails while the payload
   is actually active, the interface resynchronizes `Enabled=1` instead of
   disabling the setting. A one-second timer reloads HKCU, the section and the
   language; the state of the loaded binary is rechecked every 10 s (like the
   theme and the scheduled task state, read from the task XML) and on window
   activation; the window position is saved on close. The interface is not
   resident: closing it does not remove the payload.
8. Start with Windows: `autostart on` copies (once elevated)
   `WindowShadowTuner.exe` and `WindowShadowTunerPayload.dll` to
   `%ProgramData%\WindowShadowTuner\task`, a folder protected by the same DACL
   as the payload drop (read/execute for `Everyone`, write for administrators
   and `SYSTEM`), then registers via the PowerShell `ScheduledTasks` cmdlets a
   scheduled task `WindowShadowTuner` triggered at the current user's sign-in,
   with an interactive token at the `HighestAvailable` level, action
   `"%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe" resume`, start
   allowed on battery and no stop on battery switch. At logon, `resume` does
   nothing if `Enabled=0`; otherwise it creates the section, drops the payload
   into `%ProgramData%\WindowShadowTuner`, injects it into the session's
   `dwm.exe` (already elevated, hence no UAC) and applies the setting. The
   task therefore cannot run a binary modified by the user. `autostart off`
   removes the task via `schtasks /Delete` (the protected copy stays on disk);
   `autostart status` and the interface read the task's internal XML
   (`%SystemRoot%\System32\Tasks\WindowShadowTuner`, fallback
   `schtasks /Query /TN … /XML` parsed by the same parser) and distinguish an
   enabled, disabled, stale (wrong path) or absent task.
9. Optimizations: the payload no longer wakes up 10 times per second in
   `dwm.exe` (no wake-up at rest, event-driven wake-up); the interface does
   the `SPI_SETDROPSHADOW` toggle (≈ 300 ms) in a background thread, so −/+
   clicks do not block during that rebuild; the CLI, for its part, waits for
   the toggle to finish before returning; the interface no longer spawns
   processes to track the scheduled task state (direct reading of the local
   XML); CLI and interface poll the sequences every 5 ms instead of 25 ms.
   Measurement before optimization: 150 to 220 ms of blocking per −/+ click.
10. Payload update: `status`, `on`/`apply` and the interface compare
    `bin\WindowShadowTunerPayload.dll` to the `%ProgramData%` copy actually
    loaded by `dwm.exe` (byte-by-byte comparison). On a difference, warning
    and "Reload needed" mention; `reload` (elevated) stops `dwm.exe` (Windows
    restarts it immediately), waits for the new process then re-injects the
    DLL from `bin\`. The payload waits up to 5 s if `uDWM.dll` is not yet
    loaded in the new `dwm.exe`.

## Building

```bat
build.cmd
```

Prerequisites:

- Visual Studio 2019 Build Tools or later with the x64 C++ workload
  (detection via `vswhere.exe`, fallback to Visual Studio 2019 Build Tools);
  latest C++ standard supported by the compiler (`/std:c++23` or
  `/std:c++23preview` on a recent Visual Studio, fallback `/std:c++20`);
  Windows SDK with WinHTTP (`winhttp.lib`);
- MinHook 1.3.3 vendored in `third_party\minhook` (BSD 2-Clause, copied from
  the SoundIconHider project).

Outputs in `bin\`: `WindowShadowTuner.exe` (CLI), `WindowShadowTunerGui.exe`
(graphical interface, icon included) and `WindowShadowTunerPayload.dll`.

The icon (`src\WindowShadowTuner.ico`, `assets\appicon.png`) is regenerated
with `python tools\make_icon.py` (Pillow).

The payload is loaded by `dwm.exe` from its copy in
`%ProgramData%\WindowShadowTuner`: `bin\WindowShadowTunerPayload.dll` is
therefore not locked and `build.cmd` can always replace it. A DLL already
loaded in `dwm.exe` is never unloaded hot: after a rebuild,
`WindowShadowTuner.exe status` reports it (`Payload binary: outdated`), the
interface shows "Reload needed", and `WindowShadowTuner.exe reload` as
administrator restarts `dwm.exe` to load the new version.

### Self-check (without touching dwm.exe)

```bat
tools\selfcheck.cmd --logic-only   rem  pure checks, without uDWM or payload
tools\selfcheck.cmd                rem  full checks if uDWM matches
```

The test loads `uDWM.dll` and the payload in its own process, checks that
`uDWM.dll` matches the shared constants in `src\common\WindowShadowShared.h`
(timestamp, image size and prologues of `GetShadowParameters` and
`GetBorderBrush`), checks the cache key (zero for the original shadow, unique
on 16 bits for all settings), the encoded colour (distinct from the entry,
negligible visual difference, entry never modified) and the
`PackRequest`/`UnpackRequest` round trip, creates the section and wake-up
event, drives the section like the CLI (signalling the event on each
request) and calls `GetShadowParameters` to verify the scaled values
(50%/120%, disabled, 0%/50%, 300%/150%, 300%/0% with opacities clamped to 1).
It also checks that MinHook has indeed replaced the start of both targeted
functions. It refuses to run if a payload is already running in the session
(section already created). For each request, it performs the
`SPI_SETDROPSHADOW` toggle itself synchronously (like the CLI), without
leaving a toggle in progress on exit. With `--logic-only`, only the pure
checks (cache key, encoded colour, `PackRequest`/`UnpackRequest`) are run,
without touching `uDWM.dll` or the shared section; if `uDWM.dll` does not
match the target, the full mode stops with code 3 (explicitly ignored by CI)
and leaves the current setting intact.

The CLI has its own self-check, without touching `dwm.exe` or the registry:

```powershell
.\bin\WindowShadowTuner.exe selfcheck
```

It verifies number parsing (`ParseDword`), intensity and size/blur bounds,
configuration normalization and reset (`ResetConfigValues` keeps the
enabled/disabled state), language resolution (`fr`, `en`, invalid mode),
theme parsing (`auto`, `light`, `dark`, `clair`, `sombre`, invalid),
PowerShell escaping (`PsSingleQuote`), reading the XML of a scheduled task
(enabled, disabled, stale, absent, XML entities), task state JSON keys, JSON
escaping (`JsonEscape`), console output decoding (UTF-8 with BOM, ASCII, OEM
fallback), output capture and waiting for hidden commands (`RunHiddenCapture`,
`RunHidden`), the `schtasks` fallback on a missing task
(`QueryTaskStateViaSchtasks`), the non-empty generated version, version
comparison and extraction of the `tag_name` from a GitHub release. An offline
CLI smoke test
(`tests\smoke-cli.ps1`) checks `version`, `help` (including `reset` and
`--json`), `about`, `selfcheck`, `status --json` (valid JSON and expected
fields) and exit code 2 for an unknown command or option; it is run by CI.

### GUI smoke test (manual)

The interface cannot be tested in CI (interactive desktop required). On a
Windows machine with a graphical session, with the interface closed beforehand:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\smoke-gui.ps1
```

The script starts `WindowShadowTunerGui.exe`, checks the main window and key
controls (switch, **About** button, **Reset** button), opens the **About**
panel by clicking, checks its title, drives it with the keyboard (Tab, Esc,
Enter on **Close**, WM_CLOSE close), then closes the interface and checks that
the process exits. It refuses to run if the interface is already
open and never stops an existing process; it changes neither the shadow
setting, nor the theme, nor the language, nor the scheduled task (only the
current window position is saved again on close). Visual checking of the
theme, DPI and **Reset** button behaviour (live switch to 100%/100%) remains
manual.

## Compatibility

Targeted constants (defined once in `src\common\WindowShadowShared.h` and
used by the payload, the interface and the self-tests):

| Item | Value |
|---|---|
| `uDWM.dll` | `C:\Windows\System32\uDWM.dll`, version 10.0.26100.9949 (Windows 11 26H2, build 26300.10253) |
| PE `TimeDateStamp` | `0xD38D6597` |
| `SizeOfImage` | `0x150000` |
| `CWindowBorder::GetShadowParameters` RVA | `0x1723C` |
| Expected prologue (24 bytes) | `4C 8B 54 24 28 33 C0 4C 8B 5C 24 30 41 89 00 41 89 01 41 89 02 41 89 03` |
| `CWindowBorder::CCachedBorderBrush::GetBorderBrush` RVA | `0x1B590` |
| Expected prologue (24 bytes) | `48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 55 41 54 41 55 41 56 41 57` |

If `uDWM.dll` does not match exactly (Windows update, another build), the
payload **refuses to hook** (no crash) and the CLI displays for example
`Payload refused: uDWM.dll: unsupported build (timestamp 0x…, image 0x…)`.

### Updating after a Windows update

1. Build `tools\resolve-symbol.cpp` (once, from a developer terminal opened
   with `vcvars64.bat`):

   ```bat
   cl /nologo /O2 /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE ^
      tools\resolve-symbol.cpp /Fe:build\resolve-symbol.exe /link dbghelp.lib
   ```

2. Have it read `uDWM.dll`: it prints the timestamp, `SizeOfImage`, the PDB
   name and the Microsoft symbol server URL (even if the PDB is missing):

   ```powershell
   .\build\resolve-symbol.exe C:\Windows\System32\uDWM.dll "$env:TEMP\sym" GetShadowParameters
   .\build\resolve-symbol.exe C:\Windows\System32\uDWM.dll "$env:TEMP\sym" GetBorderBrush
   ```

3. Download the PDB to the expected location
   (`<folder>\uDWM.pdb\<key>\uDWM.pdb`, key and URL given in step 2):

   ```powershell
   $key = '443E26FB847C8E10823D10D17DA992891'   # key printed in step 2
   $dir = "$env:TEMP\sym\uDWM.pdb\$key"
   New-Item -ItemType Directory -Force $dir | Out-Null
   Invoke-WebRequest "https://msdl.microsoft.com/download/symbols/uDWM.pdb/$key/uDWM.pdb" -OutFile "$dir\uDWM.pdb"
   ```

4. Run both commands from step 2 again: they print the RVA and the first
   24 bytes (prologue) of `CWindowBorder::GetShadowParameters` and of
   `CWindowBorder::CCachedBorderBrush::GetBorderBrush`.
5. Report `kUdwmTimeDateStamp`, `kUdwmSizeOfImage`,
   `kUdwmGetShadowParametersRva`, `kUdwmExpectedPrologue`,
   `kUdwmGetBorderBrushRva`, `kUdwmExpectedBorderBrushPrologue` and
   `kUdwmVersion` in `src\common\WindowShadowShared.h` (the only file to
   modify: payload, interface and self-tests read them), then rebuild
   (`build.cmd`), run `tools\selfcheck.cmd` (payload not loaded) and
   `WindowShadowTuner.exe selfcheck`.

## Limitations and risks

- **Injection into `dwm.exe`**, a critical desktop process. A DWM crash makes
  the screen flash and the compositor restart; the strict constants and the
  verified prologue limit the risk of targeting different code, without
  eliminating it. A Windows update can invalidate the hook.
- **Actual operation in `dwm.exe` validated on this machine** (Windows 11
  26H2, build 26300.10253, uDWM 10.0.26100.9949): elevated injection
  succeeded from the `%ProgramData%\WindowShadowTuner` copy (a first attempt
  had failed: `dwm.exe`, account `DWM-1`, has no access to `C:\Perso`),
  hooks installed, `150% / 150%`, `70% / 80%`, `off`/`on` without elevation
  confirmed, `dwm.exe` still responding. Rendering was measured pixel by
  pixel on a dark background (luminance profile under a window with a dark
  title bar): −/+ clicks in the interface and `apply`/`off` commands visibly
  change the shadow (intensity 0%: no shadow at all; 50%: weakened shadow;
  100%: original shadow; 300%/150%: markedly stronger and wider shadow).
- Without the "Start with Windows" task (`autostart on`), no automatic
  persistence: after a Windows or DWM restart, run `on`/`apply` again as
  administrator, or reopen the interface and re-enable (UAC prompt). With
  the task, the setting is reapplied at logon; not tested by an actual
  Windows restart (task validated via `schtasks /Run`, result 0, and XML
  checked: `HighestAvailable`, `InteractiveToken`, start on battery allowed,
  action `WindowShadowTuner.exe resume`). The task points to the protected
  copy `%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe`: moving or
  deleting the project folder does not stop it; re-run `autostart on` after an
  update to refresh the copy. A task disabled in Task Scheduler is also
  reported and re-enabled by re-registering. It is tied to the current user
  account.
- The `%ProgramData%\WindowShadowTuner` folder (created at the first
  injection) and its payload and task copies (`task\`) remain on disk after
  `off` or `autostart off`; they can be deleted manually when no payload is
  active and the task is removed. If the folder already exists, its owner
  (Administrators, SYSTEM or current user) and the absence of a
  link/junction are checked before any drop; only administrators and `SYSTEM`
  can write to it.
- The shared section, wake-up event and publish mutex are in `Local\` with an
  `Everyone` DACL: any process in the session can read/modify the request,
  signal the event or take the mutex while the payload is running (purely
  cosmetic setting).
- Self-checks: `WindowShadowTuner.exe selfcheck` covers argument parsing,
  bounds, normalization, reset, language, theme, `PsSingleQuote`, task XML
  parsing, the `schtasks` fallback, `RunHiddenCapture`/`RunHidden`, version,
  version comparison and release tag extraction;
  `tools\selfcheck.cmd` covers both hooks (prologues and start of the
  functions replaced by MinHook), the scales, the cache key, the encoded
  colour and `PackRequest`/`UnpackRequest` (`--logic-only` for the pure
  checks only; it refuses if a payload is running). Neither actual injection,
  nor `reload`, nor task creation via PowerShell are covered automatically
  (tested manually).
- Scaling only; no directional offset, no dynamic shadows depending on the
  window position, no per-application setting.
- Graphical interface: no notification-area icon or close-to-tray; the
  interface does not relaunch at logon (only the scheduled task reapplies
  the setting). Closing the interface does not stop the payload.
- The "interface → elevated CLI (`runas`)" path was exercised for the
  "Start with Windows" switch (task creation after UAC), but not for
  enabling the setting when the payload is absent (the payload was already
  loaded during the interface tests); the elevated CLI `on` itself was
  validated.
- Multilingual: French and English for the interface and the CLI, `Language`
  setting (0 auto, 1 fr, 2 en) in HKCU; the interface segments and
  `language fr|en|auto` drive the same setting. In auto mode, the language is
  chosen from the Windows display language (tested on a French Windows);
  forced English was tested (interface and CLI). The payload's technical
  diagnostic messages (`uDWM.dll: unsupported build…`, `MinHook: …`) remain
  in English. Bilingual documentation: `README.md` / `README.en.md` and
  `CHANGELOG.md` / `CHANGELOG.en.md` (French is authoritative).
- DLL injection may be flagged by antivirus/EDR.
- During each application, "Show shadows under windows" is briefly disabled
  then re-enabled (≈ 300 ms) by the calling process (CLI or interface, or
  self-test synchronously) to force the shadows to be rebuilt; only a forced
  termination of that calling process during these 300 ms could leave the
  setting disabled (just re-enable it in the performance options). The death
  of `dwm.exe` (`reload`, crash) no longer interrupts this toggle since it is
  no longer executed in `dwm.exe`.
- The DWM cache bypass relies on `CCachedBorderBrush::GetBorderBrush` and on
  the fact that the colour is part of the cache key (verified by disassembly
  on the targeted uDWM, and protected by the prologue check). If a future
  Windows update changes this function, the payload refuses to hook instead
  of producing inconsistent rendering.

## Files

```
build.cmd                                    build (CLI, GUI, payload)
tools\version.ps1                            generates build\Version.generated.h from Git tags / APP_VERSION
.github\workflows\release.yml                GitHub Actions CI (build/tests on PR; automatic patch release on main)
.github\dependabot.yml                       weekly updates of GitHub Actions
src\common\WindowShadowShared.h              shared state, uDWM constants (single source)
src\common\Version.h / build\Version.generated.h  generated version (tools\version.ps1)
src\common\AppCommon.h                       shared CLI/interface helpers (HKCU, language, task, section)
src\common\UpdateCheck.cpp/.h                opt-in update check (WinHTTP)
src\payload\WindowShadowTunerPayload.cpp     injected DLL (uDWM hook)
src\injector\WindowShadowTuner.cpp           CLI (setting, injection, status, reload, selfcheck)
src\gui\WindowShadowTunerGui.cpp             Win32/GDI+ graphical interface
src\WindowShadowTuner.rc / .ico              icon and version of the executables
assets\appicon.png                           1024 px source of the icon
tools\make_icon.py                           regenerates the icon (Pillow)
tools\selfcheck.cpp / tools\selfcheck.cmd    hook self-check (--logic-only, skip code 3 if uDWM differs)
tools\resolve-symbol.cpp                     PDB/RVA/prologue resolution (DbgHelp)
tests\smoke-cli.ps1                          offline CLI smoke test (CI)
tests\smoke-gui.ps1                          GUI smoke test (manual, outside CI)
third_party\minhook\                         MinHook 1.3.3 (BSD 2-Clause)
LICENSE                                      GPL-3.0
AGENTS.md                                    project instructions (French only)
README.md                                    French README
README.en.md                                 English README (this file)
CHANGELOG.md / CHANGELOG.en.md               version history and errors/issues FR/EN
```

## License

Copyright © 2026 Jean-Cyril Poiraud <jclgms@gmail.com>.

GPL-3.0-or-later (`LICENSE`). The hooking logic of
`CWindowBorder::GetShadowParameters`, the radius/opacity scaling and the
refresh by `SPI_SETDROPSHADOW` toggle are adapted from HaVeN80's Windhawk mod
"Windows Shadows Tuner"
(https://github.com/ramensoftware/windhawk-mods, GPL-3.0). MinHook is
distributed under BSD 2-Clause (`third_party\minhook\LICENSE.txt`).
