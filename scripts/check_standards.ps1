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

# 1. Ensure zero Python files remain in repository
$PyFiles = Get-ChildItem -Path $Root -Recurse -File -Filter "*.py" -ErrorAction SilentlyContinue |
    Where-Object {
        $_.FullName -notmatch "\\(build|public|\.git|\.local|logs|release-packages)\\"
    }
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
$SrcFiles = Get-ChildItem -Path (Join-Path $Root "src") -File -Include "*.cpp", "*.hpp", "*.rc" -ErrorAction SilentlyContinue
$TestFiles = Get-ChildItem -Path (Join-Path $Root "tests") -File -Include "*.cpp", "*.hpp" -ErrorAction SilentlyContinue

foreach ($file in ($SrcFiles + $TestFiles)) {
    $rel = $file.FullName.Substring($Root.Length + 1)
    $lines = Get-Content -Path $file.FullName -Encoding UTF8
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
    }
}

# 4. UI dictionary must not contain parenthetical descriptions in src/i18n.cpp
$I18nPath = Join-Path $Root "src\i18n.cpp"
if (Test-Path $I18nPath) {
    $lines = Get-Content -Path $I18nPath -Encoding UTF8
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $line = $lines[$i]
        if ($line -match '^\s*\{\s*"[^"]+"\s*,\s*"([^"]+)"\s*\}') {
            $val = $Matches[1]
            if ($val -match '[（(].*[）)]') {
                Add-Violation "src\i18n.cpp:$($i + 1): UI text must not contain parenthetical descriptions: '$val'"
            }
        }
    }
}

# 5. Core modules must not depend on UI window headers
$CoreHeaders = @("app_config.cpp", "audio_spectrum.cpp", "i18n.cpp", "input_hook.cpp", "logger.cpp", "rain_engine.cpp", "stats_engine.cpp")
foreach ($name in $CoreHeaders) {
    $path = Join-Path $Root "src\$name"
    if (Test-Path $path) {
        $content = Get-Content -Path $path -Raw -Encoding UTF8
        if ($content -match '#include\s+"(editor_window|overlay_window|dialogs|tray_menu)\.hpp"') {
            Add-Violation "src\${name}: core module must not depend on UI window header"
        }
    }
}

if ($Errors.Count -gt 0) {
    Write-Host "Standards check FAILED ($($Errors.Count) violation(s)):" -ForegroundColor Red
    foreach ($e in $Errors) {
        Write-Host "  - $e" -ForegroundColor Red
    }
    exit 1
}

Write-Host "Standards check PASSED (pure C++20 repository, 0 Python files)" -ForegroundColor Green
exit 0
