. "$PSScriptRoot/toolchain.ps1"
$linker = Get-ChildItem "$macTools/llvm/*/bin/ld.lld.exe" | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
if (!$linker) { throw "Linux requires LLD with zlib support" }
$version = (Get-Content "$root/VERSION.txt" -Raw).Trim()
$nfpm = Join-Path $tools 'nfpm.exe'
foreach ($pair in @(@('x86_64','amd64'),@('aarch64','arm64'))) {
    $cpu,$arch = $pair
    $target = "$cpu-unknown-linux-musl"
    $base = "$tools/$target"
    $sysroot = "$base/$target/sysroot"
    $gcc = Get-ChildItem "$base/lib/gcc/$target" -Directory | Select-Object -First 1
    $headers = "$base/$target/include/c++/$($gcc.Name)"
    $binary = "$tools/zfm-linux-$arch"
    $jitFlags = @()
    if ($cpu -in "aarch64","arm64") { $jitFlags += "-DNOJIT" }
    & $driver @common @jitFlags "--target=$target" "--sysroot=$sysroot" "--gcc-install-dir=$($gcc.FullName)" "-fuse-ld=$linker" "-Wl,-z,stack-size=2097152" -s -static -pthread -nostdinc++ -isystem $headers -isystem "$headers/$target" "-L$sysroot/lib" @sourceFiles -o $binary
    if ($LASTEXITCODE) { throw "Linux $arch compilation failed" }
    $config = "$tools/nfpm-$arch.yaml"
    @"
name: zfm
arch: $arch
platform: linux
version: "$version"
release: "1"
maintainer: nr084
description: Z-PAQ File Manager (ZPAQ-fm) - dual-pane console manager for ZPAQ archives
license: BSD-2-Clause
contents:
  - src: '$binary'
    dst: /usr/bin/zfm
    file_info:
      mode: 0755
"@ | Set-Content $config -Encoding UTF8
    $out = New-Item "$dist/ubuntu-deb-$arch" -ItemType Directory -Force
    & $nfpm package --config $config --packager deb --target "$out/zfm_${version}_$arch.deb"
    if ($LASTEXITCODE) { throw "DEB $arch failed" }
    if ($arch -eq 'amd64') {
        $rpm = New-Item "$dist/rhel-rpm" -ItemType Directory -Force
        & $nfpm package --config $config --packager rpm --target "$rpm/zfm-$version-1.x86_64.rpm"
        if ($LASTEXITCODE) { throw 'RPM failed' }
    }
}
