<#
.SYNOPSIS
    Verify a built release: required artifacts exist, ZIP contents are complete,
    every published archive is covered by SHA256SUMS.txt with matching hashes,
    and (when -RequireSignature is set) Authenticode signatures are valid on
    the installer and on every binary inside the archives.
#>
[CmdletBinding()]
param(
    [string]$Dir = ".",
    [string]$StageDir = "",
    [string]$Version = "",
    [switch]$RequireSignature
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$fail = $false

function Fail($msg) { Write-Host "  [FAIL] $msg" -ForegroundColor Red; $script:fail = $true }
function Ok($msg)   { Write-Host "  [ OK ] $msg" -ForegroundColor Green }

Write-Host "Verifying release artifacts in '$Dir'" -NoNewline
if ($Version) { Write-Host " (version $Version)" } else { Write-Host "" }

$requiredArchives = @(
    "AncientUyghurKeyboard_Setup.exe",
    "AncientUyghurKeyboard_Portable.zip",
    "AncientUyghurKeyboard-Windows.zip",
    "AncientUyghurKeyboard_Source.zip"
)
$requiredFiles = $requiredArchives + @("SHA256SUMS.txt", "ReleaseNotes.md")

foreach ($f in $requiredFiles) {
    if (Test-Path (Join-Path $Dir $f)) { Ok "present: $f" }
    else { Fail "missing:  $f" }
}

# 1. Verify SHA256SUMS.txt covers every published archive and every hash matches.
$sumsPath = Join-Path $Dir "SHA256SUMS.txt"
$hashedNames = @{}
if (Test-Path $sumsPath) {
    foreach ($line in Get-Content $sumsPath) {
        $t = $line.Trim()
        if (-not $t) { continue }
        $parts = $t -split '\s+', 2
        if ($parts.Count -ne 2) { Fail "malformed checksum line: $t"; continue }
        $expected = $parts[0].ToLower()
        $name     = $parts[1].Trim()
        $hashedNames[$name] = $true
        $path     = Join-Path $Dir $name
        if (-not (Test-Path $path)) { Fail "checksum target missing: $name"; continue }
        $actual = (Get-FileHash -Algorithm SHA256 $path).Hash.ToLower()
        if ($actual -eq $expected) { Ok "checksum: $name" }
        else { Fail "checksum mismatch: $name" }
    }
    foreach ($arch in $requiredArchives) {
        if (-not $hashedNames.ContainsKey($arch)) {
            Fail "archive missing from SHA256SUMS.txt: $arch"
        }
    }
}

# 2. Verify ZIP archive contents include all required binaries, layouts, and fonts.
function Test-ZipContents($zipName, $expectedEntries) {
    $zipPath = Join-Path $Dir $zipName
    if (-not (Test-Path $zipPath)) { return }
    $zip = [System.IO.Compression.ZipFile]::OpenRead((Resolve-Path $zipPath).Path)
    try {
        $names = $zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') }
        foreach ($req in $expectedEntries) {
            if ($names -contains $req) { Ok "$zipName contains $req" }
            else { Fail "$zipName missing required entry: $req" }
        }
    } finally {
        $zip.Dispose()
    }
}

$commonPayload = @(
    "AncientUyghurKeyboard.exe",
    "AncientUyghurDesigner.exe",
    "AncientUyghurTsf.dll",
    "layouts/old_uyghur.json",
    "layouts/old_uyghur_qwerty.json",
    "fonts/QochoOldUyghur-Regular.ttf",
    "fonts/NotoSerifOldUyghur-Regular.ttf",
    "LICENSE",
    "README.md"
)
Test-ZipContents "AncientUyghurKeyboard-Windows.zip" $commonPayload
Test-ZipContents "AncientUyghurKeyboard_Portable.zip" ($commonPayload + @("portable.ini"))

# 3. Optional Authenticode signature verification (installer, staged binaries,
#    and binaries extracted directly from the final ZIP archives).
function Test-Signature($filePath, $label) {
    if (-not (Test-Path $filePath)) { Fail "signature target missing: $label"; return }
    $sig = Get-AuthenticodeSignature $filePath
    if ($sig.Status -eq "Valid") { Ok "signature valid: $label" }
    else { Fail "signature $($sig.Status): $label" }
}

if ($RequireSignature) {
    Test-Signature (Join-Path $Dir "AncientUyghurKeyboard_Setup.exe") "AncientUyghurKeyboard_Setup.exe"

    if ($StageDir -and (Test-Path $StageDir)) {
        foreach ($bin in @("AncientUyghurKeyboard.exe", "AncientUyghurDesigner.exe", "AncientUyghurTsf.dll")) {
            Test-Signature (Join-Path $StageDir $bin) "staged/$bin"
        }
    }

    foreach ($zipName in @("AncientUyghurKeyboard_Portable.zip", "AncientUyghurKeyboard-Windows.zip")) {
        $zipPath = Join-Path $Dir $zipName
        if (-not (Test-Path $zipPath)) { continue }
        $tmpDir = Join-Path ([System.IO.Path]::GetTempPath()) ("auk_verify_" + [Guid]::NewGuid().ToString("N"))
        try {
            Expand-Archive -Path $zipPath -DestinationPath $tmpDir -Force
            foreach ($bin in @("AncientUyghurKeyboard.exe", "AncientUyghurDesigner.exe", "AncientUyghurTsf.dll")) {
                Test-Signature (Join-Path $tmpDir $bin) "$zipName::$bin"
            }
        } finally {
            if (Test-Path $tmpDir) { Remove-Item $tmpDir -Recurse -Force -ErrorAction Ignore }
        }
    }
}

if ($fail) { Write-Host "Release verification FAILED." -ForegroundColor Red; exit 1 }
Write-Host "Release verification passed." -ForegroundColor Green
exit 0
