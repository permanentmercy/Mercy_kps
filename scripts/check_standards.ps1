<#
.SYNOPSIS
    MercyKPS C++20 coding standards & architecture gate (zero Python dependencies).
#>
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Errors = New-Object System.Collections.Generic.List[string]

function Add-Violation([string]$Message) {
    $Errors.Add($Message)
}

function Get-LineNumberAt([string]$Text, [int]$Index) {
    if ($Index -le 0) { return 1 }
    $prefix = $Text.Substring(0, [Math]::Min($Index, $Text.Length))
    return ([regex]::Matches($prefix, "`n").Count + 1)
}

# 1. Ensure zero Python files remain in repository
$PyFiles = @(Get-ChildItem -Path $Root -Recurse -File -Filter "*.py" -ErrorAction SilentlyContinue |
    Where-Object {
        $rel = $_.FullName.Substring($Root.Length + 1)
        $rel -notmatch '^(build|dist|public|\.git|\.local|logs|release-packages)\\'
    })
foreach ($f in $PyFiles) {
    $rel = $f.FullName.Substring($Root.Length + 1)
    Add-Violation "Python file is forbidden in pure C++20 repository: $rel"
}

# 2. Validate CMakeLists.txt SemVer version
$CmakePath = Join-Path $Root "CMakeLists.txt"
if (-not (Test-Path $CmakePath)) {
    Add-Violation "Missing CMakeLists.txt at repository root"
} else {
    $cmakeText = Get-Content -Path $CmakePath -Raw -Encoding UTF8
    if ($cmakeText -notmatch '(?m)^project\(\s*MercyKPS\s+VERSION\s+\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?\s+LANGUAGES\s+CXX\s*\)\s*$') {
        Add-Violation "CMakeLists.txt must declare project(MercyKPS VERSION X.Y.Z LANGUAGES CXX)"
    }
}

# 3. Inspect C++ sources in src/ and tests/
$SrcFiles = @(Get-ChildItem -Path (Join-Path $Root "src\*") -File -Include "*.cpp", "*.hpp", "*.rc" -ErrorAction SilentlyContinue)
$TestFiles = @(Get-ChildItem -Path (Join-Path $Root "tests\*") -File -Include "*.cpp", "*.hpp" -ErrorAction SilentlyContinue)

if ($SrcFiles.Count -eq 0) {
    Add-Violation "No C++ source files discovered under src/"
}

foreach ($file in ($SrcFiles + $TestFiles)) {
    $rel = $file.FullName.Substring($Root.Length + 1)
    $lines = @(Get-Content -Path $file.FullName -Encoding UTF8)
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $line = $lines[$i]
        $lineNo = $i + 1

        # No hardcoded Windows drive paths
        if ($line -match '(?i)["''][A-Z]:\\') {
            Add-Violation "${rel}:${lineNo}: hardcoded absolute drive path is forbidden"
        }

        # Runtime modules in src/ must use logger.hpp instead of stdout/stderr
        if ($rel.StartsWith("src\") -and $line -match '\b(std::cout|std::cerr|printf\s*\(|fprintf\s*\(\s*std(out|err))') {
            Add-Violation "${rel}:${lineNo}: runtime module must use logger.hpp instead of console output"
        }

        # All link libraries must be declared in CMakeLists.txt
        if ($rel.StartsWith("src\") -and $line -match '#pragma\s+comment\s*\(\s*lib\b') {
            Add-Violation "${rel}:${lineNo}: #pragma comment(lib, ...) is forbidden; declare link libraries in CMakeLists.txt"
        }

        # Hardcoded CJK string literals (wide or narrow) must live in src\i18n.cpp
        if ($rel.StartsWith("src\") -and $file.Name -ne "i18n.cpp") {
            $codePart = $line -replace '//.*$', ''
            if ($codePart -match 'L?"[^"]*[\u4e00-\u9fff]') {
                Add-Violation "${rel}:${lineNo}: hardcoded Chinese UI string literal must be moved to src\i18n.cpp"
            }
        }
    }
}

# 4. Zero silent catch audit in src/*.cpp
$SrcCppFiles = @(Get-ChildItem -Path (Join-Path $Root "src\*") -File -Include "*.cpp" -ErrorAction SilentlyContinue)
foreach ($file in $SrcCppFiles) {
    $rel = $file.FullName.Substring($Root.Length + 1)
    $raw = Get-Content -Path $file.FullName -Raw -Encoding UTF8
    if (-not $raw) { continue }
    $catchMatches = [regex]::Matches($raw, 'catch\s*\([^)]*\)\s*\{\s*(?://[^\r\n]*\s*|/\*[\s\S]*?\*/\s*)*\}')
    foreach ($m in $catchMatches) {
        $lineNo = Get-LineNumberAt $raw $m.Index
        Add-Violation "${rel}:${lineNo}: silent empty catch block is forbidden; log or handle the error"
    }
}

# 5. I18n zh/en parity, parenthetical description ban, and missing-key audit
$I18nPath = Join-Path $Root "src\i18n.cpp"
$I18nKeys = New-Object 'System.Collections.Generic.HashSet[string]'
if (-not (Test-Path $I18nPath)) {
    Add-Violation "Missing src\i18n.cpp"
} else {
    $i18nRaw = Get-Content -Path $I18nPath -Raw -Encoding UTF8
    $dictMatches = [regex]::Matches($i18nRaw, '\{\s*"([^"]+)"\s*,\s*\{\s*L"([^"]*)"\s*,\s*L"([^"]*)"\s*\}\s*\}')
    if ($dictMatches.Count -eq 0) {
        Add-Violation "src\i18n.cpp: failed to parse kDict entries"
    }
    foreach ($m in $dictMatches) {
        $key = $m.Groups[1].Value
        $zh = $m.Groups[2].Value
        $en = $m.Groups[3].Value
        $lineNo = Get-LineNumberAt $i18nRaw $m.Index

        if (-not $I18nKeys.Add($key)) {
            Add-Violation "src\i18n.cpp:${lineNo}: duplicate i18n key '$key'"
        }
        if ([string]::IsNullOrWhiteSpace($zh)) {
            Add-Violation "src\i18n.cpp:${lineNo}: empty zh_CN translation for key '$key'"
        }
        if ([string]::IsNullOrWhiteSpace($en)) {
            Add-Violation "src\i18n.cpp:${lineNo}: empty en_US translation for key '$key'"
        }
        if ($zh -match '[（(].*[）)]') {
            Add-Violation "src\i18n.cpp:${lineNo}: UI text must not contain parenthetical descriptions: '$zh'"
        }
        if ($en -match '[（(].*[）)]') {
            Add-Violation "src\i18n.cpp:${lineNo}: UI text must not contain parenthetical descriptions: '$en'"
        }
    }

    foreach ($file in $SrcCppFiles) {
        $rel = $file.FullName.Substring($Root.Length + 1)
        $raw = Get-Content -Path $file.FullName -Raw -Encoding UTF8
        if (-not $raw) { continue }
        $callMatches = [regex]::Matches($raw, '\bI18n::w\(\s*"([^"]+)"\s*\)')
        foreach ($m in $callMatches) {
            $usedKey = $m.Groups[1].Value
            if (-not $I18nKeys.Contains($usedKey)) {
                $lineNo = Get-LineNumberAt $raw $m.Index
                Add-Violation "${rel}:${lineNo}: I18n::w(`"$usedKey`") key not found in src\i18n.cpp kDict"
            }
        }
    }
}

# 6. Core modules (.cpp and .hpp) must not depend on UI window headers
$CoreHeaders = @(
    "app_config.cpp", "app_config.hpp",
    "audio_spectrum.cpp", "audio_spectrum.hpp",
    "i18n.cpp", "i18n.hpp",
    "input_hook.cpp", "input_hook.hpp",
    "logger.cpp", "logger.hpp",
    "process_monitor.cpp", "process_monitor.hpp",
    "rain_engine.cpp", "rain_engine.hpp",
    "stats_engine.cpp", "stats_engine.hpp",
    "updater.cpp", "updater.hpp"
)
foreach ($name in $CoreHeaders) {
    $path = Join-Path $Root "src\$name"
    if (Test-Path $path) {
        $content = Get-Content -Path $path -Raw -Encoding UTF8
        if ($content -match '#include\s+"(editor_window|overlay_window|dialogs|color_picker_dialog|update_dialog|toast|tray_menu|ui_primitives)\.hpp"') {
            Add-Violation "src\${name}: core module must not depend on UI window header"
        }
    }
}

# 7. PowerShell script syntax audit
$PsScripts = @(Get-ChildItem -Path (Join-Path $Root "scripts\*") -File -Include "*.ps1" -ErrorAction SilentlyContinue)
foreach ($psFile in $PsScripts) {
    $rel = $psFile.FullName.Substring($Root.Length + 1)
    $tokens = $null
    $parseErrors = $null
    [void][System.Management.Automation.Language.Parser]::ParseFile($psFile.FullName, [ref]$tokens, [ref]$parseErrors)
    if ($parseErrors -and $parseErrors.Count -gt 0) {
        foreach ($err in $parseErrors) {
            $lineNo = $err.Extent.StartLineNumber
            Add-Violation "${rel}:${lineNo}: PowerShell syntax error: $($err.Message)"
        }
    }
}

# 8. Release executable size gate (< 5 MB) when built
$ReleaseExe = Join-Path $Root "build\Release\MercyKPS.exe"
if (Test-Path $ReleaseExe) {
    $exeBytes = (Get-Item $ReleaseExe).Length
    $maxBytes = 5 * 1024 * 1024
    if ($exeBytes -ge $maxBytes) {
        Add-Violation ("build\Release\MercyKPS.exe exceeds 5 MB limit: {0} bytes" -f $exeBytes)
    }
}

if ($Errors.Count -gt 0) {
    Write-Host "Standards check FAILED ($($Errors.Count) violation(s)):" -ForegroundColor Red
    foreach ($e in $Errors) {
        Write-Host "  - $e" -ForegroundColor Red
    }
    exit 1
}

Write-Host "Standards check PASSED (pure C++20 repository, 0 Python files, $($I18nKeys.Count) i18n keys verified)" -ForegroundColor Green
exit 0
