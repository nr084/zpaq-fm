[CmdletBinding()]
param([ValidateSet('Win64','All')][string]$Platform='All',[switch]$LocalCompiler)
. "$PSScriptRoot/toolchain.ps1"
$upxTag = (Get-StableRelease 'upx/upx').tag_name.TrimStart('v')
$upx = Join-Path $tools "upx-$upxTag-win64/upx.exe"
if (!(Test-Path $upx)) { throw "Missing $upx" }
$targets = @(
    @('x86_64','x64'),
    @('i686','x86'),
    @('aarch64','arm64')
)
foreach ($pair in $targets) {
    $cpu,$arch = $pair
    if ($Platform -eq 'Win64' -and $arch -ne 'x64') { continue }
    $folder = New-Item "$dist/win-$arch" -ItemType Directory -Force
    $exe = Join-Path $folder.FullName "zfm-$arch.exe"
    $resource = Join-Path $tools "icon-$arch.o"
    & "$bin/$cpu-w64-mingw32-windres.exe" -I "$root/assets" "$root/assets/zfm.rc" $resource
    if ($LASTEXITCODE) { throw "Resource compilation failed for $arch" }
    $jitFlags = @()
    if ($cpu -eq "aarch64") { $jitFlags += "-DNOJIT" }
    & $clang @jitFlags "--target=$cpu-w64-mingw32" -std=c++17 -O2 -DNDEBUG -DNOMINMAX -static @sourceFiles $resource -ladvapi32 -lbcrypt -o $exe
    if ($LASTEXITCODE) { throw "Windows $arch compilation failed" }
    if ($arch -ne 'arm64') {
        & $upx --best --lzma $exe
        if ($LASTEXITCODE) { throw "UPX failed on $arch" }
    }
    if ($arch -eq 'x64') {
        & $exe --version
        if ($LASTEXITCODE) { throw 'Win64 smoke test failed' }
    }
}
if ($Platform -eq 'All') {
    $sdk = Get-ChildItem "$macTools/sdk" -Directory -Filter '*.sdk' | Sort-Object Name -Descending | Select-Object -First 1
    $appleBin = Get-ChildItem "$macTools/llvm/*/bin/llvm-lipo.exe" | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty DirectoryName
    if (!$sdk -or !$appleBin -or !(Test-Path $apfs)) { throw 'Missing macOS SDK, linker tools or apfs' }
    $stage = New-Item "$tools/mac-$([guid]::NewGuid())" -ItemType Directory
    foreach ($cpu in 'x86_64','arm64') {
        $jitFlags = @()
        if ($cpu -in "aarch64","arm64") { $jitFlags += "-DNOJIT" }
        & $driver @common @jitFlags "--target=$cpu-apple-macos12" -isysroot $sdk.FullName "-fuse-ld=$appleBin/ld64.lld.exe" -mlinker-version=711 -stdlib=libc++ @sourceFiles -o "$tools/mac-$cpu"
        if ($LASTEXITCODE) { throw "Mac $cpu compilation failed" }
    }
    & "$appleBin/llvm-lipo.exe" -create "$tools/mac-x86_64" "$tools/mac-arm64" -output "$stage/zfm"
    if ($LASTEXITCODE) { throw 'Universal merge failed' }
    'Z-PAQ File Manager (ZPAQ-fm) 1.0. Copy zfm to a writable directory. In Terminal run ./zfm.' | Set-Content "$stage/README.txt" -Encoding ASCII
    $out = New-Item "$dist/macos-universal" -ItemType Directory -Force
    $image = "$tools/$($stage.Name).dmg"
    # Windows files lack POSIX execute bits. Supply the Darwin mode for zfm.
    $meta = New-Item "$tools/$($stage.Name)-metadata" -ItemType Directory
    $record = @{
        original = 'zfm'
        materialized = 'zfm'
        kind = 'file'
        materializedKind = 'file'
        nativeCaptured = $true
        payload = @{ sha256 = (Get-FileHash "$stage/zfm").Hash.ToLowerInvariant(); size = (Get-Item "$stage/zfm").Length }
        darwin = @{ uid = 0; gid = 0; mode = 33261; flags = 0 }
    }
    @{ version = 1; generation = 1; records = @($record) } |
        ConvertTo-Json -Depth 6 | Set-Content "$meta/manifest.json" -Encoding ASCII
    & $apfs pack $stage.FullName $image --fs hfs+ --volname ZPAQ-fm --compression zlib --metadata-root $meta.FullName
    if ($LASTEXITCODE) { throw 'DMG creation failed' }
    $listing = & $apfs list $image / --long
    if ($LASTEXITCODE -or !($listing -match "^-rwxr-xr-x.* zfm$")) { throw "Missing executable permission in DMG" }
    $verify = Join-Path $tools "$($stage.Name)-verify"
    & $apfs extract $image -C $verify --verify
    if ($LASTEXITCODE -or (Get-FileHash "$verify/zfm").Hash -ne (Get-FileHash "$stage/zfm").Hash) {
        throw 'Universal executable did not round-trip through DMG'
    }
    & "$appleBin/llvm-lipo.exe" "$verify/zfm" -verify_arch x86_64 arm64
    if ($LASTEXITCODE) { throw 'Universal DMG is missing an architecture' }
    Move-Item -LiteralPath $image -Destination "$out/ZPAQ-fm-macos-universal.dmg" -Force
}
@('Z-PAQ File Manager (ZPAQ-fm) build',"Clang $expected",$channel,"UPX $upxTag","Built $([DateTime]::UtcNow.ToString('u'))") | Set-Content "$root/BUILD-METADATA.txt" -Encoding ASCII
