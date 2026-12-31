# File/layer: packaging/windows/repro-compare.ps1 | PowerShell 7, release engineering
# Testing: repro-windows.yml (CI); run by hand over two trees built from one commit
#
# Compares two Windows builds of one commit (ADR-0035): every .exe and
# .dll under each tree's build and build-win32 folders must match byte for
# byte, which gates; the release zip and the symbols zip (its PDBs record
# the build's paths) are reported, and the zip becomes a gate once it has
# held over several runs.
#
# Usage: pwsh packaging/windows/repro-compare.ps1 <rootA> <rootB>
#        pwsh packaging/windows/repro-compare.ps1 -Hash <root> -Out <manifest>
#        pwsh packaging/windows/repro-compare.ps1 -ManifestA <file> -ManifestB <file>
# Each root holds build\, build-win32\ and dist\ (the staged zips). A
# manifest is one tree's SHA-256 per file, "<sha256> <path under the
# root>", so builds on two runners compare without moving their trees;
# two trees on one machine also say where a differing file differs.

[CmdletBinding(DefaultParameterSetName = 'Trees')]
param(
    [Parameter(Mandatory, Position = 0, ParameterSetName = 'Trees')] [string] $RootA,
    [Parameter(Mandatory, Position = 1, ParameterSetName = 'Trees')] [string] $RootB,
    [Parameter(Mandatory, ParameterSetName = 'Hash')] [string] $Hash,
    [Parameter(Mandatory, ParameterSetName = 'Hash')] [string] $Out,
    [Parameter(Mandatory, ParameterSetName = 'Manifests')] [string] $ManifestA,
    [Parameter(Mandatory, ParameterSetName = 'Manifests')] [string] $ManifestB
)

$ErrorActionPreference = 'Stop'

function Get-Binaries([string] $root) {
    $found = foreach ($tree in 'build', 'build-win32') {
        $dir = Join-Path $root $tree
        if (Test-Path $dir) {
            Get-ChildItem -LiteralPath $dir -Recurse -File -Include *.exe, *.dll |
                Where-Object { $_.FullName -notmatch '[\\/]CMakeFiles[\\/]' }
        }
    }
    $prefix = (Resolve-Path $root).Path.TrimEnd('\') + '\'
    $found | ForEach-Object { $_.FullName.Substring($prefix.Length) }
}

function Get-Sha([string] $path) { (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash }

# path under the root -> SHA-256, for the binaries and dist\'s zips
function Get-Manifest([string] $root) {
    $m = [ordered]@{}
    foreach ($n in (@(Get-Binaries $root) | Sort-Object)) { $m[$n] = Get-Sha (Join-Path $root $n) }
    foreach ($z in Get-ChildItem -LiteralPath (Join-Path $root 'dist') -Filter *.zip -ErrorAction SilentlyContinue |
            Sort-Object Name) {
        $m["dist\$($z.Name)"] = Get-Sha $z.FullName
    }
    $m
}

function Read-Manifest([string] $file) {
    $m = [ordered]@{}
    foreach ($line in Get-Content -LiteralPath $file) {
        if ($line -notmatch '^([0-9A-Fa-f]{64}) (.+)$') { Write-Host "::error::$file has a line that isn't '<sha256> <path>': $line"; exit 1 }
        $m[$Matches[2]] = $Matches[1].ToUpperInvariant()
    }
    $m
}

if ($PSCmdlet.ParameterSetName -eq 'Hash') {
    $m = Get-Manifest $Hash
    $m.GetEnumerator() | ForEach-Object { "$($_.Value) $($_.Key)" } | Set-Content -LiteralPath $Out -Encoding utf8NoBOM
    Write-Host "hashed $($m.Count) files of $Hash into $Out"
    exit 0
}

# The first differing byte and how many differ, so the log says where
function Show-Diff([string] $a, [string] $b) {
    $x = [IO.File]::ReadAllBytes($a); $y = [IO.File]::ReadAllBytes($b)
    if ($x.Length -ne $y.Length) { Write-Host "    sizes $($x.Length) and $($y.Length)"; return }
    $first = -1; $n = 0
    for ($i = 0; $i -lt $x.Length; $i++) { if ($x[$i] -ne $y[$i]) { $n++; if ($first -lt 0) { $first = $i } } }
    Write-Host ("    {0} bytes differ, the first at offset 0x{1:X}" -f $n, $first)
}

$trees = $PSCmdlet.ParameterSetName -eq 'Trees'
if ($trees) { $mA = Get-Manifest $RootA; $mB = Get-Manifest $RootB }
else { $mA = Read-Manifest $ManifestA; $mB = Read-Manifest $ManifestB }

$namesA = @($mA.Keys | Where-Object { $_ -notlike 'dist\*' })
$namesB = @($mB.Keys | Where-Object { $_ -notlike 'dist\*' })
$bad = @()
foreach ($n in ($namesA + $namesB | Sort-Object -Unique)) {
    if (($namesA -notcontains $n) -or ($namesB -notcontains $n)) { $bad += $n; Write-Host "ONLY IN ONE TREE: $n"; continue }
    if ($mA[$n] -ne $mB[$n]) {
        $bad += $n; Write-Host "DIFFERS: $n"
        if ($trees) { Show-Diff (Join-Path $RootA $n) (Join-Path $RootB $n) }
        else { Write-Host "    first $($mA[$n])`n    second $($mB[$n])" }
    }
}
Write-Host "binaries compared: $($namesA.Count); different: $($bad.Count)"

# A tree with no havne.exe, ecuio.dll or surrogate compared nothing that
# matters: an empty pair of folders would read as reproducible
$missing = @()
foreach ($want in 'havne.exe', 'ecuio.dll', 'ecuio-j2534-surrogate.exe') {
    foreach ($tree in @(@('first', $namesA), @('second', $namesB))) {
        if (-not ($tree[1] | Where-Object { ($_ -split '\\')[-1] -eq $want })) { $missing += "$want ($($tree[0]) tree)" }
    }
}
if ($missing.Count) {
    Write-Host "::error::nothing to compare for: $($missing -join ', ')"
    exit 1
}

# Reported, not gated
foreach ($z in @($mA.Keys | Where-Object { $_ -like 'dist\*' })) {
    $same = $mB.Contains($z) -and ($mA[$z] -eq $mB[$z])
    $name = ($z -split '\\')[-1]
    $status = if ($same) { 'match' } else { 'differ' }
    Write-Host "zip ${name}: $status"
    if (-not $same) { Write-Host "::warning::$name differs between the two builds (reported, not gated)" }
}

if ($bad.Count) {
    Write-Host "::error::not reproducible: $($bad -join ', ')"
    exit 1
}
Write-Host 'reproducible: every executable and DLL matches'
