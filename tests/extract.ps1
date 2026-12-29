# Windows diagnostic only. Keep the fixtures for profiling.
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
try {
    . ./toolchain.ps1
    $work=New-Item -ItemType Directory -Path ".tools/extract-test-$([guid]::NewGuid())"
    $classic=(Resolve-Path .tools/reference/zpaq.exe).Path
    $franz=(Resolve-Path .tools/reference/zpaqfranz-full.exe).Path
    & $clang -O2 -DNDEBUG -DNOMINMAX -std=c++17 -static -Isrc tests/extract_regression.cpp src/archive_engine.cpp vendor/zpaq/libzpaq.cpp -ladvapi32 -o "$work/check.exe"
    if($LASTEXITCODE){throw 'Regression build failed'}
    Set-Location $work.FullName
    Write-Host "Fixtures in $work"
    function Add-TestSnapshot($exe,$archive,$item){
        & $exe a $archive $item -method 10 -threads 2 2>&1 | Out-File "$archive-$item.log"
        if($LASTEXITCODE){throw "Failed adding $item to $archive"}
    }
    [IO.File]::WriteAllText("$work/first.txt",'first file')
    [IO.File]::WriteAllText("$work/last.txt",'last file')
    $random=[Random]::new(518)
    $buf=[byte[]]::new(1MB)
    $stream=[IO.File]::Create("$work/payload.bin")
    try {foreach($i in 1..128){$random.NextBytes($buf);$stream.Write($buf,0,$buf.Length)}} finally {$stream.Dispose()}
    foreach($item in 'first.txt','payload.bin','last.txt'){
        Add-TestSnapshot $classic z.zpaq $item
        Add-TestSnapshot $franz f.zpaq $item
    }
    New-Item -ItemType Directory dataset/small | Out-Null
    foreach($i in 1..70){[IO.File]::WriteAllText("$work/dataset/small/$i.txt",'shared fragment')}
    [IO.File]::WriteAllText("$work/dataset/repeat.bin",'shared fragment')
    Add-TestSnapshot $classic tree.zpaq dataset
    [IO.File]::WriteAllText("$work/dataset/small/1.txt",'snapshot two changed')
    Add-TestSnapshot $classic tree.zpaq dataset
    ./check.exe
    if($LASTEXITCODE){throw 'Extraction regression'}
} finally {Pop-Location}

