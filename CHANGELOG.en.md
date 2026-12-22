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
