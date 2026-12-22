# Changelog — WindowShadowTuner

[Français](CHANGELOG.md) | **English**

All dates are in YYYY-MM-DD format.

> **Convention**: in each release, the **"Errors and issues"** section comes
> first and clearly states what broke, regressed or remains limited (✅ fixed,
> ⚠️ open limitation, ❌ untested).

## ⚠️ Known issues (current state)

- ❌ **Untested**: full Windows restart (`autostart` task validated through
  `schtasks /Run` and XML reading), another user account.
- ⚠️ **uDWM build dependency**: the payload targets exactly `uDWM.dll`
  10.0.26100.9949 (Windows 11 26H2, build 26300.10253); with another build the
  payload refuses to hook without crashing and the full self-check exits with
  code 3 (pure checks remain available through `--logic-only`).
- ⚠️ **Injection into `dwm.exe`**: critical desktop process; antivirus/EDR may
  flag it, and a DWM crash makes the screen flicker.
- ⚠️ **update-check**: requires network access; when no release is published
  on the GitHub repository (HTTP 404), the command/button shows a clean error
  (exit code 1), with no automatic download or execution.
- ⚠️ **Local version**: without an exact tag on HEAD, the local binary reports
  `X.Y.Z-dev-dirty`; CI injects the clean tag version.

## 2026-12-23 — Version 1.0.3: keyboard-usable About panel

### Fixes

- **About panel**: full keyboard navigation — Tab/Shift+Tab between the
  repository link, the release link (when present), "Check for updates" and
  "Close", Enter/Space to activate, Esc to close, visible focus ring; initial
  focus on **Close**, skipping the absent release link and the update button
  while checking.

### Tests

- `build.cmd` OK; `tests\smoke-gui.ps1` extended (Tab does not close, Esc and
  Enter on **Close** close the panel) OK; visual check of the focus ring.

## 2026-12-22 — Version 1.0.2: audit fixes (protected task, injection, fallback, tests and CI)

### ⚠️ Errors and issues

- ✅ **Elevated task on a user-modifiable executable**: `autostart on` now
  copies `WindowShadowTuner.exe` and its DLL to
  `%ProgramData%\WindowShadowTuner\task` (protected folder: write restricted
  to administrators and `SYSTEM`) and the task runs that copy. The project
  folder can be moved or modified without granting administrator rights.
  Re-run `autostart on` after an update to refresh the copy; the protected
  copy stays after `autostart off`.
- ✅ **Injection timeout**: `InjectDll` frees the remote DLL path only when the
  `LoadLibraryW` thread has finished (`WAIT_OBJECT_0`); on timeout the small
  block stays allocated to avoid a use-after-free in `dwm.exe`.
- ✅ **`schtasks` fallback**: `QueryTaskState` falls back to
  `QueryTaskStateViaSchtasks` when the task file is empty or unreadable after
  opening (not only when `CreateFileW` fails).
- ✅ **Shared message**: the interface's `ReadRuntime` reads `shared->message`
  with `wcsnlen` and a bounded copy (`wmemcpy_s` + terminator) instead of
  `wcsncpy_s(..., _TRUNCATE)` on a buffer not guaranteed to be terminated.
- ✅ **Elevated CLI timeout**: `RunCliElevated` now reports a distinct timeout;
  the interface shows "still running" instead of a false success and lets the
  timer resynchronize the state.
- ✅ **CI**: pushes to `main` touching `tests/**`, `tools/**` or the workflow
  also run build and tests; the automatic patch release is created only when
  `src/**` or `build.cmd` changed.
- ✅ **Repository owner and URL**: one shared constant
  (`src\common\UpdateCheck.h`) is used by the GitHub API, release links and the
  About panel.
- ✅ **Hidden process launch**: `RunHidden` delegates to `RunHiddenCapture`
  (one implementation of process creation/wait/timeout).
- ✅ **Protected task verified on this machine**: after accepting UAC,
  `autostart on` created
  `%ProgramData%\WindowShadowTuner\task\WindowShadowTuner.exe` and its DLL
  (hashes identical to `bin\`, DACL: read/execute for `Everyone`, full control
  for Administrators and `SYSTEM`), the task points to that protected path
  (`schtasks /Run` → last result 0) and `autostart status` reports "enabled".

### Tests

- `build.cmd` OK; `WindowShadowTuner.exe selfcheck` OK (including
  `ResetConfigValues`, `RunHiddenCapture`, `RunHidden` and
  `QueryTaskStateViaSchtasks` on a missing task); `tools\selfcheck.cmd
  --logic-only` OK; full `tools\selfcheck.cmd` stopped cleanly (exit code 2)
  because a payload was already active in `dwm.exe`.
- `tests\smoke-cli.ps1` OK under Windows PowerShell 5.1 and PowerShell 7;
  `tests\smoke-gui.ps1` OK (graphical session).
- CLI `reset` rechecked enabled (100%/100% applied) and disabled (100%/100%
  saved, `Enabled=0` kept, no UAC prompt); 50%/50% enabled setting restored.
- `update-check` and `about` checked: release URL and link built from the
  shared constant.

## 2026-12-22 — Version 1.0.1: reset, `status --json`, `schtasks` XML fallback and GUI smoke test

### ⚠️ Errors and issues

- ✅ **`schtasks /Query` fallback**: when the task's internal XML file was
  unreadable, the fallback counted any existing task as enabled, even when
  disabled or pointing to another path. It now calls
  `schtasks /Query /TN … /XML` and parses the output with the same parser
  (absent, enabled, disabled, stale); console output is decoded as UTF-16/UTF-8
  with an OEM code page fallback.
- ⚠️ **GUI smoke test**: manual only (interactive desktop required, not run by
  CI); visual checking of theme, DPI and live application of the **Reset**
  button remains manual.

### New features

- **Reset**: **Reset** button in the window footer and
  `WindowShadowTuner.exe reset` command; sets `Intensity` and `Size` back to
  100% (original shadow) without changing `Enabled`. If the setting is
  enabled, it is reapplied immediately (no UAC if the payload is ready); if
  disabled, only the default values are saved, without UAC.
- **`status --json`**: same state as `status` as UTF-8 JSON with stable English
  keys (`version`, `enabled`, `intensity`, `size`, `autostart`,
  `udwmVersion`, `payload` with `present`, `state`, `message`, `outdated`,
  `applied`, `appliedEnabled`, `appliedIntensity`, `appliedSize`,
  `requestSeq`, `appliedSeq`, `pending`). `help` and self-check updated
  (`JsonEscape`, task state keys, console decoding).
- **GUI smoke test** (`tests\smoke-gui.ps1`, manual and documented in the
  READMEs): starts the interface, checks controls (including **About** and
  **Reset**), opens/closes the **About** panel then closes the interface;
  refuses to run if the interface is already open and does not modify
  settings.
- **CI**: the existing workflow now also runs the extended CLI smoke test
  (`help` with `reset`/`--json`, valid and complete `status --json`, unknown
  option → exit code 2).

### Tests

- `build.cmd` OK (local version `1.0.0-dirty`, next CI release `v1.0.1`);
  `WindowShadowTuner.exe selfcheck` OK (new JSON, state keys and console
  decoding checks); `tools\selfcheck.cmd --logic-only` OK; full
  `tools\selfcheck.cmd` stopped cleanly (exit code 2) because a payload was
  already active in `dwm.exe` (setting left untouched).
- `tests\smoke-cli.ps1` OK (`help` with `reset` and `--json`, valid and
  complete `status --json`, unknown option → exit code 2).
- `tests\smoke-gui.ps1` OK on a graphical session; visual capture of the
  window footer (**Reset** button on the right, centred version, no overlap).
- Interface **Reset** button verified: 50%/50% → 100%/100% with `Enabled=1`
  kept and live application (`appliedIntensity=100`, `appliedSize=100`); 50%/50%
  setting restored afterwards through the CLI.
- CLI `reset` verified enabled (100%/100% applied) and disabled (100%/100%
  saved, `Enabled=0`, no UAC prompt, payload consistent); 50%/50% enabled
  setting restored.
- `schtasks /Query /XML` fallback verified with a temporary test program
  (`RunHiddenCapture` + `DecodeConsoleText` + `QueryTaskStateViaSchtasks`): XML
  retrieved (1,450 bytes) and `enabled` state reported like the direct task
  file read.
- CI: existing workflow extended through the larger `smoke-cli` (triggered on
  pushes to `main` and on pull requests).

## 2026-12-22 — Version 1.0.0: opt-in update-check, tag-based version, shared CI and tidied sources

### ⚠️ Errors and issues

- ⚠️ **Network required for `update-check`**: WinHTTP call only on explicit
  action; no automatic call, no download. The repository has no published
  release available for an online test yet, so the 404 path was checked (exit
  code 1 and explicit message) and parsing/comparison are covered by offline
  self-tests.
- ⚠️ **Full payload self-check**: still tied to the local `uDWM.dll` and
  refuses to run when a payload is already running; CI runs
  `tools\selfcheck.cmd --logic-only` and treats exit code 3 (different uDWM)
  from the full mode as a skip.
- ⚠️ **Untested**: full Windows restart, another user account; enlarged About
  panel not compared on other themes/DPI.

### New features

- **Opt-in update check** (`src\common\UpdateCheck.cpp/.h`):
  `WindowShadowTuner.exe update-check` and a "Check for updates" button in the
  About panel (background thread, result shown in the panel), FR/EN messages,
  WinHTTP timeouts, response size limit, `tag_name` extraction, semantic
  version comparison (a final release is newer than a `-dev` build).
- **Tag-based version**: `tools\version.ps1` generates
  `build\Version.generated.h` (`APP_VERSION` in CI, otherwise latest tag with
  `-dev`/`-dirty` suffix). The old `1.0.<commit count>` scheme is gone;
  `src\common\Version.h`, `.rc` resources, CLI and GUI all use the generated
  header.
- **Shared CI** (`.github\workflows\release.yml`, `.github\dependabot.yml`)
  modelled on KeyBacklightSync: pull requests → build + self-checks + smoke
  test without release; push to `main` touching `src/**` or `build.cmd` (and
  manual dispatch) → next patch calculation, build with `APP_VERSION`, check
  that `version` matches the tag, self-checks (`selfcheck`, `--logic-only`,
  payload if uDWM matches), smoke test, `SHA256SUMS.txt`, portable archive
  `WindowShadowTuner-vX.Y.Z.zip` (binaries + payload + README/CHANGELOG FR/EN +
  LICENSE) and `gh release create --target <sha>`, actions pinned to SHAs.
- **C++**: `build.cmd` picks `/std:c++23` (or `/std:c++23preview`) on recent
  MSVC and falls back to `/std:c++20` on Visual Studio 2019 Build Tools.
- **Sources and tests**: shared headers moved to `src\common\`
  (`AppCommon.h`, `WindowShadowShared.h`, `Version.h`, `UpdateCheck.*`),
  untracked `vc140.pdb` removed; new offline `tests\smoke-cli.ps1`; CLI
  `selfcheck` extended (generated version, comparison, tag extraction);
  `tools\selfcheck.cmd` gained `--logic-only` and skip code 3; `selfcheck.cmd`
  uses the same C++ detection as `build.cmd`.
- **Documentation**: `README.en.md`, `CHANGELOG.md`, `CHANGELOG.en.md` and
  `AGENTS.md` created; `README.md` updated (update-check, tag-based version,
  CI, C++, self-checks, files).
- **Harmonised About panel** with KeyBacklight Sync and TraySlim: 480 × 470
  window (instead of 460 × 450), rounded corners, accented **Close** button,
  "Check for updates" button greyed out while checking, clickable release link
  (`https://github.com/JC-LGMS/WindowShadowTuner/releases/tag/v<version>`) when
  a newer version is found (also printed by the CLI `update-check`).

### Tests

- `build.cmd` OK; `WindowShadowTuner.exe selfcheck` OK (including version,
  version comparison, tag extraction); `tests\smoke-cli.ps1` OK;
  `tools\selfcheck.cmd --logic-only` OK; `update-check` checked offline
  (HTTP 404 → exit code 1, explicit message); visual check of the About panel
  (125% DPI, dark theme).
