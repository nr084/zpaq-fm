$ErrorActionPreference='Stop'
$version=(Get-Content "$PSScriptRoot/VERSION.txt" -Raw).Trim()
if($version -notmatch '^[0-9]+(\.[0-9]+)+$'){throw "Invalid VERSION.txt: $version"}
$machines=@{
 'win-x64/zfm-x64.exe'=0x8664
 'win-x86/zfm-x86.exe'=0x014c
 'win-arm64/zfm-arm64.exe'=0xaa64
}
$targets=@{
 'win-x64/zfm-x64.exe'='4D-5A'
 'win-x86/zfm-x86.exe'='4D-5A'
 'win-arm64/zfm-arm64.exe'='4D-5A'
 "ubuntu-deb-amd64/zfm_${version}_amd64.deb"='21-3C-61-72-63-68-3E-0A'
 "ubuntu-deb-arm64/zfm_${version}_arm64.deb"='21-3C-61-72-63-68-3E-0A'
 "rhel-rpm/zfm-$version-1.x86_64.rpm"='ED-AB-EE-DB'
 'macos-universal/ZPAQ-fm-macos-universal.dmg'='6B-6F-6C-79'
}
$inputs=@(Get-ChildItem "$PSScriptRoot/src" -File)
$inputs+=Get-Item "$PSScriptRoot/vendor/zpaq/libzpaq.cpp","$PSScriptRoot/vendor/zpaq/libzpaq.h","$PSScriptRoot/vendor/zpaq/franz_block.inc","$PSScriptRoot/VERSION.txt"
$latest=$inputs | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
$errors=@()
if(-not (Get-Content "$PSScriptRoot/BUILD-METADATA.txt" | Where-Object { $_ -eq 'LLVM API verified' })){
    throw 'Release requires a verified stable LLVM version'
}
foreach($note in Get-ChildItem (Join-Path $PSScriptRoot "dists/$version") -Recurse -Filter 'BUILD-NOTE.txt' -File -ErrorAction SilentlyContinue){$errors+="Forbidden release file $($note.FullName)"}
foreach($asset in 'assets/zfm-icon.png','assets/zfm-icon.ico','assets/zfm.rc') {
    $assetPath=Join-Path $PSScriptRoot $asset
    if(!(Test-Path -LiteralPath $assetPath -PathType Leaf)){$errors+="Missing $asset"}
}
foreach($doc in 'NOTICE.txt','GUIDE.ru.txt','GUIDE.en.txt') {
    $docPath=Join-Path $PSScriptRoot $doc
    if(!(Test-Path -LiteralPath $docPath -PathType Leaf)) { $errors+="Missing $doc"; continue }
    $bytes=[IO.File]::ReadAllBytes($docPath)
    if($bytes.Length -ge 3 -and $bytes[0]-eq 0xEF -and $bytes[1]-eq 0xBB -and $bytes[2]-eq 0xBF) { $errors+="$doc has UTF-8 BOM" }
}
foreach($name in $targets.Keys){
    $path=Join-Path $PSScriptRoot "dists/$version/$name"
    if(!(Test-Path -LiteralPath $path -PathType Leaf)){$errors+="Missing $name";continue}
    $file=Get-Item -LiteralPath $path
    $stream=$file.OpenRead()
    try {
        if ($name.EndsWith(".dmg")) { $null = $stream.Seek(-512,[IO.SeekOrigin]::End) }
        $header=New-Object byte[] 8
        if($stream.Read($header,0,8) -ne 8 -or ![BitConverter]::ToString($header).StartsWith($targets[$name])){$errors+="Invalid header $name"}
        if($machines.ContainsKey($name)){
            # MZ alone cannot distinguish the three Windows builds.
            $reader=[IO.BinaryReader]::new($stream)
            $stream.Position=0x3c
            $pe=$reader.ReadUInt32()
            if($pe -lt 64 -or $pe -gt ($stream.Length-26)){throw "Invalid PE offset in $name"}
            $stream.Position=$pe
            if($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne $machines[$name]){
                throw "Unexpected PE signature or machine in $name"
            }
            $stream.Position=$pe+24
            $magic=if($machines[$name] -eq 0x014c){0x10b}else{0x20b}
            if($reader.ReadUInt16() -ne $magic){throw "Unexpected PE optional header in $name"}
        }
    } finally { $stream.Dispose() }
    if($file.LastWriteTimeUtc -lt $latest.LastWriteTimeUtc){$errors+="Stale $name"}
}
if($errors.Count){throw ($errors -join [Environment]::NewLine)}
Write-Output 'Distribution names, PE architectures, file signatures and timestamps checked.'

# Inspect the actual payloads, including RPM, rather than relying on the container magic.
foreach ($package in $targets.Keys | Where-Object { $_ -match '\.(rpm|deb)$' }) {
    $packagePath = Join-Path $PSScriptRoot "dists/$version/$package"
    $arch = if ($package -match 'arm64') { 'arm64' } else { 'amd64' }
    $expectedMachine = if ($arch -eq 'arm64') { 183 } else { 62 }
    $destination = New-Item "$PSScriptRoot/.tools/verify-$([guid]::NewGuid())" -ItemType Directory
    $payload = $packagePath
    if ($package.EndsWith('.deb')) {
        & tar.exe -xf $packagePath -C $destination.FullName 'data.tar.*'
        if ($LASTEXITCODE) { throw "Cannot open $package" }
        $payload = (Get-ChildItem $destination.FullName -Filter 'data.tar.*').FullName
    }
    & tar.exe -xf $payload -C $destination.FullName
    if ($LASTEXITCODE) { throw "Cannot extract $package" }
    $binary = Join-Path $destination.FullName 'usr/bin/zfm'
    $bytes = [IO.File]::ReadAllBytes($binary)
    if ([BitConverter]::ToString($bytes,0,6) -ne '7F-45-4C-46-02-01' -or
        [BitConverter]::ToUInt16($bytes,18) -ne $expectedMachine -or
        (Get-FileHash $binary).Hash -ne (Get-FileHash "$PSScriptRoot/.tools/zfm-linux-$arch").Hash) {
        throw "Unexpected ELF payload in $package"
    }
    # Require conventional static ELF64 executables, not static PIE or a
    # dynamic loader with an empty list of shared libraries.
    $ph = [BitConverter]::ToUInt64($bytes,32)
    $stride = [BitConverter]::ToUInt16($bytes,54)
    $count = [BitConverter]::ToUInt16($bytes,56)
    if ([BitConverter]::ToUInt16($bytes,16) -ne 2 -or $stride -ne 56 -or
        $ph -lt 64 -or $ph + $count * $stride -gt $bytes.Length) {
        throw "Invalid ELF program header table in $package"
    }
    $executable = $false
    for ($i=0; $i -lt $count; ++$i) {
        $offset = $ph + $i * $stride
        $type = [BitConverter]::ToUInt32($bytes,$offset)
        if ($type -in 2,3) { throw "Dynamic ELF segment $type in $package" }
        if ($type -eq 1 -and ([BitConverter]::ToUInt32($bytes,$offset+4) -band 1)) {
            $executable = $true
        }
    }
    if (!$executable) { throw "Missing executable segment in $package" }
    Write-Output "Verified $package ($arch, static ELF, SHA-256)"
}
