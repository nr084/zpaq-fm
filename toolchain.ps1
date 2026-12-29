$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$tools = Join-Path $root '.tools'
$releaseVersion=(Get-Content "$root/VERSION.txt" -Raw).Trim()
if($releaseVersion -notmatch '^[0-9]+(\.[0-9]+)+$'){throw 'Invalid VERSION.txt'}
$dist = Join-Path $root "dists/$releaseVersion"
$sourceFiles = @('src/zpaqfm.cpp','src/console_gui.cpp','src/archive_engine.cpp','vendor/zpaq/libzpaq.cpp') |
    ForEach-Object { (Resolve-Path (Join-Path $root $_)).Path }

function Get-StableRelease([string]$Repo) {
    $cache = Join-Path $tools (($Repo.Split('/')[-1]) + '-latest.json')
    if ((Test-Path $cache) -and (Get-Item $cache).LastWriteTime.Date -eq (Get-Date).Date) {
        $release = Get-Content $cache -Raw | ConvertFrom-Json
    } else {
        $release = Invoke-RestMethod "https://api.github.com/repos/$Repo/releases/latest" -TimeoutSec 30
        $release | ConvertTo-Json -Depth 8 | Set-Content $cache -Encoding UTF8
    }
    if ($release.draft -or $release.prerelease -or !$release.tag_name) { throw "Invalid release for $Repo" }
    return $release
}

$channel = 'LLVM API verified'
try {
    $llvm = Get-StableRelease 'llvm/llvm-project'
    $expected = $llvm.tag_name -replace '^llvmorg-', ''
} catch [System.Net.WebException], [System.Net.Http.HttpRequestException] {
    $channel = 'LLVM API unavailable, fallback to locally recorded version'
    $record = Get-Content "$root/BUILD-METADATA.txt" -Raw
    if ($record -notmatch '(?m)^Clang ([0-9.]+)') { throw }
    $expected = $Matches[1]
}
$mingw = Get-StableRelease 'mstorsjo/llvm-mingw'
$bin = Join-Path $tools "llvm-mingw-$($mingw.tag_name)-ucrt-x86_64/bin"
$clang = Join-Path $bin 'clang++.exe'
$driver = Join-Path $bin "clang-$($expected.Split('.')[0]).exe"
foreach ($exe in $clang,$driver) {
    $banner = & $exe --version | Select-Object -First 1
    if ($banner -notmatch '^clang version ([0-9.]+)' -or $Matches[1] -ne $expected) {
        throw "Expected Clang $expected, found $banner"
    }
}
Write-Host "Clang $expected ($channel)"
$env:Path = "$bin;$env:Path"
$common = @('--driver-mode=g++','--no-default-config','-std=c++17','-O2','-DNDEBUG','-Dunix')
$macTools = Join-Path $root '.tools/macos'
if (!(Test-Path $macTools)) { throw "Local .tools/macos is required" }
$apfs = Join-Path $macTools 'dmg/v0.18.0/apfs.exe'
