# Testing Standards

MercyKPS keeps a pure C++20, zero-external-runtime test suite wired into CTest (`NativeCoreTests` in `tests/test_native_core.cpp`).

## 1. Required Verification Gate

Run before every commit or release:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/check_standards.ps1
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

On Windows hosts where MSBuild incremental `tlog` triggers `FileTracker` `MSB4018`, run from a **Developer Command Prompt for VS (x64)** (or initialize `vcvars64.bat` via `vswhere.exe`):

```cmd
cmake --build build --config Release -- /t:Rebuild /p:TrackFileAccess=false /p:UseMultiToolTask=false && ctest --test-dir build -C Release --output-on-failure
```

### Pass Criteria
- `scripts/check_standards.ps1` exits `0` (0 Python files, valid SemVer, zero hardcoded drive paths, zero console output in `src/`, zero empty `catch`, zero `#pragma comment(lib, ...)`, zero hardcoded CJK `L"..."` literals outside `src/i18n.cpp`, full zh/en i18n parity, core modules free of UI headers, valid PowerShell syntax).
- `Release` build succeeds with **0 warnings** and produces `MercyKPS.exe < 5 MB`.
- `ctest --test-dir build -C Release --output-on-failure` reports `100% tests passed`.

## 2. Writing Unit Tests (`tests/test_native_core.cpp`)

1. **Pure Core Scope**: Test core logic without requiring live GUI windows, global hooks, audio hardware, or network access. UI-only code must stay thin and delegate rules/parsing/math to testable core modules.
2. **Isolation & Cleanup**: Any filesystem test must use `ScopedTempDir` (RAII) so tests never leave artifacts in the repo or user config directory. Never read or mutate `setting.json` or `settings/`.
3. **Deterministic Assertions**: Use `ASSERT_TRUE`, `ASSERT_FALSE`, `ASSERT_EQ`, and `ASSERT_NEAR` with explicit tolerances for floating-point checks.
4. **Edge-Case Coverage**: Every new core feature or bug fix must include:
   - Default / empty / `nullptr` input behavior
   - Boundary and clamping values
   - Roundtrip persistence (load -> save -> load) for config fields
   - Both `zh_CN` and `en_US` lookup checks for newly centralized i18n keys
5. **Restore Global State**: Tests that mutate global singletons (for example `I18n::set_language`) must restore the default state before returning.

## 3. Manual UI Smoke Checklist

For changes affecting Win32 windows, dialogs, or tray behavior:
- Open Editor, Add Key, Settings, Profile, Color Picker, and Update dialogs cleanly with no visual clipping or stuck `WM_CAPTURE`.
- Switch language between `zh_CN` and `en_US` and confirm immediate text refresh across editor, dialogs, and tray menu.
- Verify closing the editor or any modal dialog leaves zero orphan timers, GDI handles, or locked `MercyKPS.exe` processes.
- Confirm window position persistence clamps properly across multi-monitor work areas.