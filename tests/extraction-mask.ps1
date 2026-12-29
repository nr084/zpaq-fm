# Windows integration test. Keep generated files separate from release artifacts.
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    . ./toolchain.ps1
    $work=".tools/mask-$([guid]::NewGuid())"
    New-Item -ItemType Directory "$work/data" | Out-Null
    $gui=Get-Content src/console_gui.cpp -Raw -Encoding UTF8
    $event='do { event = readEvent(); } while(WheelEvent::isWheel(event));'
    if(!$gui.Contains($event)){throw 'Console input hook changed'}
    $gui=$gui.Replace('static std::ostream stream(&screen());','return std::cout; static std::ostream stream(&screen());').Replace('std::pair<int, int> terminalSize() {','std::pair<int, int> terminalSize() { extern int testWidth; return {testWidth,30};')
    $gui.Replace($event,'extern int syntheticEvent(); event = syntheticEvent();') |
        Set-Content "$work/gui.cpp" -Encoding UTF8
    & $clang -Isrc -std=c++17 -DNOMINMAX -static -O0 tests/extraction-mask.cpp "$work/gui.cpp" src/archive_engine.cpp vendor/zpaq/libzpaq.cpp -lbcrypt -ladvapi32 -o "$work/test.exe"
    if($LASTEXITCODE){throw 'Mask test compilation failed'}
    & "$work/test.exe" "$work/data" > $null
    if($LASTEXITCODE){throw 'Mask test failed'}
} finally {
    Pop-Location
}
