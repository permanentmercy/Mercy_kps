<#
.SYNOPSIS
    MercyKPS standardized release automation CLI (pure PowerShell, zero Python).

.DESCRIPTION
    Subcommands:
      prepare <version> [-Summary "..."] [-NotesFile "..."] [-DryRun] [-Yes] [-Push] [-AllowDirty] [-SkipChecks]
      notes   <tag_or_version> [output_file]
      package <tag_or_version> [-OutDir release-packages] [-PrebuiltExe "..."] [-CleanOut] [-RequireInstaller] [-SkipInstaller]
      verify  <out_dir>
      banner  [version] [output_file]
#>
param(
    [Parameter(Position = 0, Mandatory = $true)]
    [ValidateSet("prepare", "notes", "package", "verify", "banner")]
    [string]$Command,

    [Parameter(Position = 1)]
    [string]$Arg1 = "",

    [Parameter(Position = 2)]
    [string]$Arg2 = "",

    [string]$Summary = "",
    [string]$NotesFile = "",
    [string]$OutDir = "release-packages",
    [string]$PrebuiltExe = "",
    [switch]$DryRun,
    [switch]$Yes,
    [switch]$Push,
    [switch]$AllowDirty,
    [switch]$SkipChecks,
    [switch]$CleanOut,
    [switch]$RequireInstaller,
    [switch]$SkipInstaller
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$CmakePath = Join-Path $Root "CMakeLists.txt"
$ChangelogPath = Join-Path $Root "CHANGELOG.md"
$BannerDefaultPath = Join-Path $Root "docs\release-banner.png"
$MaxExeBytes = 5MB
$Utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Normalize-Version([string]$Raw) {
    $v = $Raw.Trim()
    if ($v.StartsWith("v")) { $v = $v.Substring(1) }
    if ($v -notmatch '^(\d+)\.(\d+)\.(\d+)(?:-[0-9A-Za-z.-]+)?$') {
        throw "Invalid semantic version: '$Raw' (expected X.Y.Z)"
    }
    return $v
}

function Compare-SemVer([string]$A, [string]$B) {
    $na = Normalize-Version $A
    $nb = Normalize-Version $B
    $ma = [regex]::Match($na, '^(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?$')
    $mb = [regex]::Match($nb, '^(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?$')
    for ($i = 1; $i -le 3; $i++) {
        $va = [int]$ma.Groups[$i].Value
        $vb = [int]$mb.Groups[$i].Value
        if ($va -ne $vb) { return $va.CompareTo($vb) }
    }
    $pa = $ma.Groups[4].Value
    $pb = $mb.Groups[4].Value
    if (-not $pa -and -not $pb) { return 0 }
    if (-not $pa) { return 1 }
    if (-not $pb) { return -1 }

    $partsA = $pa.Split('.')
    $partsB = $pb.Split('.')
    $len = [Math]::Min($partsA.Length, $partsB.Length)
    for ($i = 0; $i -lt $len; $i++) {
        $ia = $partsA[$i]
        $ib = $partsB[$i]
        if ($ia -ceq $ib) { continue }
        $numA = 0
        $numB = 0
        $isNumA = [int]::TryParse($ia, [ref]$numA)
        $isNumB = [int]::TryParse($ib, [ref]$numB)
        if ($isNumA -and $isNumB) { return $numA.CompareTo($numB) }
        if ($isNumA) { return -1 }
        if ($isNumB) { return 1 }
        return [string]::CompareOrdinal($ia, $ib)
    }
    return $partsA.Length.CompareTo($partsB.Length)
}

function Resolve-OutputPath([string]$RawPath) {
    return $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($RawPath)
}

function Read-ProjectVersion {
    $text = [System.IO.File]::ReadAllText($CmakePath, $Utf8NoBom)
    $m = [regex]::Match($text, '(?m)^project\(\s*MercyKPS\s+VERSION\s+([^\s)]+)\s+LANGUAGES\s+CXX\s*\)\s*$')
    if (-not $m.Success) { throw "Could not locate project(MercyKPS VERSION ...) in CMakeLists.txt" }
    return $m.Groups[1].Value
}

function Write-ProjectVersion([string]$NewVer) {
    $text = [System.IO.File]::ReadAllText($CmakePath, $Utf8NoBom)
    $rx = [regex]'(?m)^(project\(\s*MercyKPS\s+VERSION\s+)([^\s)]+)(\s+LANGUAGES\s+CXX\s*\))(\r?)$'
    $updated = $rx.Replace($text, "`${1}$NewVer`${3}`${4}", 1)
    if ($updated -eq $text) { throw "Failed to update version in CMakeLists.txt" }
    [System.IO.File]::WriteAllText($CmakePath, $updated, $Utf8NoBom)
}

function Extract-ChangelogSection([string]$ChangelogText, [string]$Version) {
    $escaped = [regex]::Escape($Version)
    $m = [regex]::Match($ChangelogText, "(?m)^## \[$escaped\](?:\s*-\s*.*)?\r?$")
    if (-not $m.Success) { throw "Section '## [$Version]' not found in CHANGELOG.md" }
    $start = $m.Index + $m.Length
    $rest = $ChangelogText.Substring($start)
    $next = [regex]::Match($rest, '(?m)^## \[')
    $body = if ($next.Success) { $rest.Substring(0, $next.Index) } else { $rest }
    return $body.Trim()
}

function New-ReleaseBanner([string]$Version, [string]$OutputPath) {
    $ver = Normalize-Version $Version
    $resolvedOut = Resolve-OutputPath $OutputPath
    if ($PSVersionTable.PSEdition -ne 'Desktop') {
        $winPs = Get-Command powershell.exe -ErrorAction SilentlyContinue
        if (-not $winPs) {
            throw "Release banner generation on PowerShell 7 requires Windows PowerShell (powershell.exe) for System.Drawing"
        }
        & $winPs.Source -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath banner $ver $resolvedOut
        if ($LASTEXITCODE -ne 0) {
            throw "Windows PowerShell banner generation failed with exit code $LASTEXITCODE"
        }
        return
    }

    Add-Type -AssemblyName System.Drawing
    $w = 1280; $h = 420
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit

        # Monochrome OLED dark background
        $g.Clear([System.Drawing.Color]::FromArgb(255, 9, 9, 11))

        # Subtle grid
        $gridPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(20, 255, 255, 255), 1)
        for ($x = 0; $x -lt $w; $x += 40) { $g.DrawLine($gridPen, $x, 0, $x, $h) }
        for ($y = 0; $y -lt $h; $y += 40) { $g.DrawLine($gridPen, 0, $y, $w, $y) }
        $gridPen.Dispose()

        # Outer subtle card border
        $borderPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 39, 39, 42), 2)
        $g.DrawRectangle($borderPen, 24, 24, $w - 48, $h - 48)
        $borderPen.Dispose()

        # Keycap accent blocks on the right
        $keyBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 24, 24, 27))
        $keyAccent = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 250, 250, 250))
        $keyBorder = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(255, 63, 63, 70), 2)
        $keyFont = New-Object System.Drawing.Font("Segoe UI", 22, [System.Drawing.FontStyle]::Bold)
        $fgLight = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 244, 244, 245))
        $fgDark = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 9, 9, 11))
        $sf = New-Object System.Drawing.StringFormat
        $sf.Alignment = [System.Drawing.StringAlignment]::Center
        $sf.LineAlignment = [System.Drawing.StringAlignment]::Center

        $caps = @("Z", "X", "C", "V")
        for ($i = 0; $i -lt $caps.Count; $i++) {
            $kx = 820 + $i * 96
            $ky = 155
            $rect = New-Object System.Drawing.RectangleF($kx, $ky, 82, 82)
            $isLit = ($i -eq 1)
            $g.FillRectangle($(if ($isLit) { $keyAccent } else { $keyBrush }), $rect)
            $g.DrawRectangle($keyBorder, $kx, $ky, 82, 82)
            $g.DrawString($caps[$i], $keyFont, $(if ($isLit) { $fgDark } else { $fgLight }), $rect, $sf)
        }

        # Title & Version badge
        $titleFont = New-Object System.Drawing.Font("Segoe UI", 54, [System.Drawing.FontStyle]::Bold)
        $subFont = New-Object System.Drawing.Font("Segoe UI", 18, [System.Drawing.FontStyle]::Regular)
        $badgeFont = New-Object System.Drawing.Font("Consolas", 18, [System.Drawing.FontStyle]::Bold)
        $mutedBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 161, 161, 170))

        $g.DrawString("MercyKPS", $titleFont, $fgLight, 84, 108)

        $badgeRect = New-Object System.Drawing.RectangleF(88, 212, 160, 40)
        $g.FillRectangle($keyAccent, $badgeRect)
        $g.DrawString("v$ver", $badgeFont, $fgDark, $badgeRect, $sf)

        $g.DrawString("Native C++20  |  Win32 + GDI+ + WASAPI  |  < 1 MB", $subFont, $mutedBrush, 88, 274)

        $dir = Split-Path -Parent $resolvedOut
        if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
        $bmp.Save($resolvedOut, [System.Drawing.Imaging.ImageFormat]::Png)

        $keyBrush.Dispose(); $keyAccent.Dispose(); $keyBorder.Dispose(); $keyFont.Dispose()
        $fgLight.Dispose(); $fgDark.Dispose(); $sf.Dispose()
        $titleFont.Dispose(); $subFont.Dispose(); $badgeFont.Dispose(); $mutedBrush.Dispose()
    } finally {
        $g.Dispose()
        $bmp.Dispose()
    }
    Write-Host "Generated release banner (v$ver): $resolvedOut"
}

function Write-Sha256Sums([string]$Dir, [string[]]$Files) {
    $lines = foreach ($f in $Files) {
        $h = (Get-FileHash -Path $f -Algorithm SHA256).Hash.ToUpperInvariant()
        "$h  $([System.IO.Path]::GetFileName($f))"
    }
    $sumsPath = Join-Path $Dir "SHA256SUMS.txt"
    [System.IO.File]::WriteAllText($sumsPath, ($lines -join "`n") + "`n", $Utf8NoBom)
    return $sumsPath
}

function Verify-Sha256Sums([string]$Dir) {
    $sumsPath = Join-Path $Dir "SHA256SUMS.txt"
    if (-not (Test-Path $sumsPath)) { throw "Missing $sumsPath" }
    $verified = 0
    foreach ($line in (Get-Content -Path $sumsPath -Encoding UTF8)) {
        $s = $line.Trim()
        if (-not $s) { continue }
        $parts = $s -split '\s+', 2
        if ($parts.Count -ne 2) { throw "Malformed SHA256SUMS line: '$line'" }
        $expected = $parts[0].ToUpperInvariant()
        $fname = $parts[1].Trim()
        $target = Join-Path $Dir $fname
        if (-not (Test-Path $target)) { throw "Listed artifact not found: $target" }
        $actual = (Get-FileHash -Path $target -Algorithm SHA256).Hash.ToUpperInvariant()
        if ($actual -ne $expected) { throw "SHA-256 mismatch for ${fname}: expected $expected, got $actual" }
        Write-Host "OK  $actual  $fname"
        $verified++
    }
    if ($verified -eq 0) { throw "SHA256SUMS.txt contains no entries" }
}

function Find-Iscc {
    $cmd = Get-Command iscc -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $cands = New-Object System.Collections.Generic.List[string]
    if (${env:ProgramFiles(x86)}) {
        $cands.Add((Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe"))
    }
    if ($env:ProgramFiles) {
        $cands.Add((Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe"))
    }
    if ($env:LOCALAPPDATA) {
        $cands.Add((Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"))
    }
    foreach ($c in $cands) {
        if ($c -and (Test-Path $c)) { return $c }
    }
    return $null
}

switch ($Command) {
    "banner" {
        $ver = if ($Arg1) { Normalize-Version $Arg1 } else { Read-ProjectVersion }
        $out = if ($Arg2) { Resolve-OutputPath $Arg2 } else { $BannerDefaultPath }
        New-ReleaseBanner $ver $out
    }

    "notes" {
        if (-not $Arg1) { throw "Usage: release.ps1 notes <tag_or_version> [output_file]" }
        $ver = Normalize-Version $Arg1
        $projVer = Read-ProjectVersion
        if ($projVer -ne $ver) { throw "Version mismatch: CMakeLists.txt has $projVer, expected $ver" }
        $cl = [System.IO.File]::ReadAllText($ChangelogPath, $Utf8NoBom)
        $notes = Extract-ChangelogSection $cl $ver
        if (-not $notes) { throw "Release notes for $ver in CHANGELOG.md are empty" }
        if ($Arg2) {
            $outPath = Resolve-OutputPath $Arg2
            $dir = Split-Path -Parent $outPath
            if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
            [System.IO.File]::WriteAllText($outPath, $notes + "`n", $Utf8NoBom)
            Write-Host "Wrote release notes for v$ver to $outPath"
        } else {
            Write-Output $notes
        }
    }

    "verify" {
        if (-not $Arg1) { throw "Usage: release.ps1 verify <out_dir>" }
        Verify-Sha256Sums $Arg1
    }

    "package" {
        if (-not $Arg1) { throw "Usage: release.ps1 package <tag_or_version> [options]" }
        $ver = Normalize-Version $Arg1
        $projVer = Read-ProjectVersion
        if ($projVer -ne $ver) { throw "Version mismatch: CMakeLists.txt has $projVer, expected $ver" }

        $outFull = if ([System.IO.Path]::IsPathRooted($OutDir)) { $OutDir } else { Join-Path $Root $OutDir }
        if ((Test-Path $outFull) -and @(Get-ChildItem -Path $outFull -Force).Count -gt 0) {
            if (-not $CleanOut) { throw "Output directory $outFull is not empty. Pass -CleanOut." }
            Remove-Item -Recurse -Force $outFull
        }
        New-Item -ItemType Directory -Path $outFull -Force | Out-Null

        if ($PrebuiltExe) {
            $exeSrc = if ([System.IO.Path]::IsPathRooted($PrebuiltExe)) { $PrebuiltExe } else { Join-Path $Root $PrebuiltExe }
        } else {
            $buildDir = Join-Path $Root "build"
            & cmake -S $Root -B $buildDir -A x64; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
            & cmake --build $buildDir --config Release --parallel; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
            & ctest --test-dir $buildDir -C Release --output-on-failure; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
            $exeSrc = Join-Path $buildDir "Release\MercyKPS.exe"
            if (-not (Test-Path $exeSrc)) { $exeSrc = Join-Path $buildDir "MercyKPS.exe" }
        }
        if (-not (Test-Path $exeSrc)) { throw "Expected MercyKPS.exe not found: $exeSrc" }

        $exeSize = (Get-Item $exeSrc).Length
        $exeMb = [math]::Round($exeSize / 1MB, 3)
        Write-Host "Native C++20 MercyKPS.exe size: $exeSize bytes ($exeMb MB)"
        if ($exeSize -gt $MaxExeBytes) { throw "MercyKPS.exe exceeds 5 MB budget: $exeMb MB" }

        $stageDir = Join-Path $Root "dist\MercyKPS"
        if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
        New-Item -ItemType Directory -Path $stageDir -Force | Out-Null
        Copy-Item -Path $exeSrc -Destination (Join-Path $stageDir "MercyKPS.exe") -Force

        $cl = [System.IO.File]::ReadAllText($ChangelogPath, $Utf8NoBom)
        $notes = Extract-ChangelogSection $cl $ver
        $releaseNotesMd = "# MercyKPS v$ver`n`n$notes`n"
        $notesPath = Join-Path $outFull "RELEASE_NOTES.md"
        [System.IO.File]::WriteAllText($notesPath, $releaseNotesMd, $Utf8NoBom)

        $zipStage = Join-Path $outFull "_zip_stage\MercyKPS"
        New-Item -ItemType Directory -Path $zipStage -Force | Out-Null
        Copy-Item (Join-Path $stageDir "MercyKPS.exe") (Join-Path $zipStage "MercyKPS.exe") -Force
        Copy-Item $notesPath (Join-Path $zipStage "RELEASE_NOTES.md") -Force
        foreach ($doc in @("README.md", "LICENSE", "CHANGELOG.md")) {
            $dp = Join-Path $Root $doc
            if (Test-Path $dp) { Copy-Item $dp (Join-Path $zipStage $doc) -Force }
        }

        $zipPath = Join-Path $outFull "MercyKPS_${ver}_windows_x64_portable.zip"
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [System.IO.Compression.ZipFile]::CreateFromDirectory(
            (Join-Path $outFull "_zip_stage"),
            $zipPath,
            [System.IO.Compression.CompressionLevel]::Optimal,
            $false
        )
        Remove-Item -Recurse -Force (Join-Path $outFull "_zip_stage")

        $artifacts = New-Object System.Collections.Generic.List[string]
        $artifacts.Add($zipPath)

        if (-not $SkipInstaller) {
            $iscc = Find-Iscc
            if ($iscc) {
                $issPath = Join-Path $Root "scripts\installer.iss"
                Write-Host "Building Windows x64 installer with Inno Setup..."
                & $iscc "/DMyAppVersion=$ver" "/DMySourceDir=$stageDir" "/DMyOutputDir=$outFull" "/DMyRepoRoot=$Root" $issPath
                if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
                $setupPath = Join-Path $outFull "MercyKPS_${ver}_windows_x64_setup.exe"
                if (-not (Test-Path $setupPath)) { throw "Expected installer not found: $setupPath" }
                $artifacts.Add($setupPath)
            } elseif ($RequireInstaller) {
                throw "Inno Setup compiler (iscc.exe) not found, but -RequireInstaller was specified"
            } else {
                Write-Host "Inno Setup (iscc.exe) not found; skipping Windows installer build."
            }
        }

        $sumsPath = Write-Sha256Sums $outFull $artifacts.ToArray()
        Verify-Sha256Sums $outFull
        Write-Host "Checksums written to: $sumsPath"
    }

    "prepare" {
        if (-not $Arg1) { throw "Usage: release.ps1 prepare <version> [options]" }
        $newVer = Normalize-Version $Arg1
        $tag = "v$newVer"
        $today = (Get-Date).ToString("yyyy-MM-dd")
        $curVer = Read-ProjectVersion
        if ((Compare-SemVer $newVer $curVer) -le 0) {
            throw "New version $newVer must be greater than current version $curVer"
        }

        if (-not $DryRun -and -not $AllowDirty) {
            $dirty = (& git -C $Root status --porcelain)
            if ($dirty) { throw "Working tree is not clean. Commit or stash changes first (or pass -AllowDirty)." }
        }
        $localTag = (& git -C $Root tag --list $tag)
        if ($localTag) { throw "Git tag $tag already exists locally" }

        $cl = [System.IO.File]::ReadAllText($ChangelogPath, $Utf8NoBom)
        if ($cl -match "(?m)^## \[$([regex]::Escape($newVer))\]") {
            throw "CHANGELOG.md already contains version $newVer"
        }
        $unrelMatch = [regex]::Match($cl, '(?m)^## \[Unreleased\]\s*\r?$')
        if (-not $unrelMatch.Success) { throw "CHANGELOG.md is missing '## [Unreleased]'" }

        $body = if ($NotesFile) { [System.IO.File]::ReadAllText($NotesFile, $Utf8NoBom).Trim() } else { Extract-ChangelogSection $cl "Unreleased" }
        $sumClean = $Summary.Trim()
        $combined = if ($sumClean -and $body) { "$sumClean`n`n$body" } elseif ($sumClean) { $sumClean } elseif ($body) { $body } else {
            throw "CHANGELOG.md '## [Unreleased]' is empty; pass -Summary or -NotesFile"
        }
        $bannerMd = "![MercyKPS v$newVer](https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v$newVer/docs/release-banner.png)"
        if ($combined -notmatch [regex]::Escape($bannerMd)) {
            $combined = "$bannerMd`n`n$combined"
        }

        $nl = if ($cl.Contains("`r`n")) { "`r`n" } else { "`n" }
        $combinedNormalized = ($combined -replace "`r?`n", $nl)

        $afterUnrel = $cl.Substring($unrelMatch.Index + $unrelMatch.Length)
        $nextHdr = [regex]::Match($afterUnrel, '(?m)^## \[')
        $rest = if ($nextHdr.Success) { $afterUnrel.Substring($nextHdr.Index) } else { "" }
        $prefix = $cl.Substring(0, $unrelMatch.Index)
        $newCl = "${prefix}## [Unreleased]${nl}${nl}## [$newVer] - $today${nl}${nl}${combinedNormalized}${nl}" + $(if ($rest) { "${nl}${rest}" } else { "" })

        if (-not $SkipChecks) {
            Write-Host "[1/4] Running pre-release standards gate..."
            & (Join-Path $Root "scripts\check_standards.ps1")
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }

        Write-Host "[2/4] Release plan: $curVer -> $newVer (tag $tag, date $today)"
        if ($DryRun) { Write-Host "[dry-run] No files modified."; exit 0 }
        if (-not $Yes) {
            $ans = Read-Host "Proceed to update files, commit, and tag ${tag}? [y/N]"
            if ($ans -notin @("y", "Y", "yes", "YES")) { Write-Host "Aborted."; exit 1 }
        }

        Write-Host "[3/4] Updating CMakeLists.txt and CHANGELOG.md..."
        Write-ProjectVersion $newVer
        [System.IO.File]::WriteAllText($ChangelogPath, $newCl, $Utf8NoBom)
        if (-not (Test-Path $BannerDefaultPath)) {
            New-ReleaseBanner $newVer $BannerDefaultPath
        } else {
            Write-Host "Preserving existing release banner: $BannerDefaultPath"
        }

        Write-Host "[4/4] Creating commit and tag $tag..."
        & git -C $Root add CMakeLists.txt CHANGELOG.md docs/release-banner.png; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & git -C $Root commit -m "chore(release): release $tag"; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        $tagMsg = "Release $tag`n`n$combined"
        $tagMsg | & git -C $Root tag -a $tag -F -; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        if ($Push) {
            $branch = (& git -C $Root rev-parse --abbrev-ref HEAD).Trim()
            & git -C $Root push origin $branch; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
            & git -C $Root push origin $tag; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }
    }
}
