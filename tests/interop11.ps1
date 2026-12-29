$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$priorPassword=$env:ZFM_PASSWORD
Push-Location $root
try {
$work="$root/.tools/it-$([Guid]::NewGuid())"
New-Item -ItemType Directory "$work/data/empty" |Out-Null
$version=(Get-Content VERSION.txt -Raw).Trim()
Copy-Item "dists/$version/win-x64/zfm-x64.exe" "$work/zfm.exe"
$zpaq="$root/.tools/reference/zpaq.exe"
$franz="$root/.tools/reference/zpaqfranz-full.exe"
Push-Location $work
try{
"Running $work"
function Invoke-FmCheck {
 $result=& ./zfm.exe @args
 if($LASTEXITCODE){throw "FM failed $args $result"}
 $result
}
function Test-Content($a,$b){
 if((Get-FileHash $a).Hash -ne (Get-FileHash $b).Hash){throw "Mismatch $a $b"}
}
function Test-Ref($cli,$name,$dest,[string[]]$extra){
 & $cli x $name -to "$dest/" -threads 1 @extra *> "$dest.log"
 if($LASTEXITCODE){Get-Content "$dest.log" -Tail 8;throw "reference $name"}
 Test-Content data/block.bin "$dest/data/block.bin"
}
[IO.File]::WriteAllText("$work/zpaq.ini","[ZPAQ]`r`nThreads=2`r`nBlockSize=0`r`nCompressionLevel=1`r`nDefaultViewDirName=Текущая`r`nFranzEncoder=0`r`n",[Text.Encoding]::Unicode)
Invoke-FmCheck --set ForceAddIdenticalFiles=1
if(!(Select-String -Path zfm.ini -SimpleMatch -Pattern 'DefaultViewDirName=Текущая')){throw 'Import'}
$buf=[byte[]]::new(2300000);[Random]::new(97).NextBytes($buf)
[IO.File]::WriteAllBytes("$work/data/block.bin",$buf)
'first version'|Set-Content data/info.txt
New-Item -ItemType File data/zero|Out-Null
Invoke-FmCheck --add archive.zpaq data
Invoke-FmCheck --history archive.zpaq
Invoke-FmCheck --test archive.zpaq
Test-Ref $zpaq archive.zpaq out1
if(!(Test-Path -LiteralPath 'out1/data/zero' -PathType Leaf) -or (Get-Item 'out1/data/zero').Length -ne 0){throw 'Empty file lost'}
Test-Ref $franz archive.zpaq out2
Invoke-FmCheck --set engine=franz CompressionLevel=6
'second version' |Set-Content data/info.txt
Invoke-FmCheck --add archive.zpaq data
Invoke-FmCheck --rollback archive.zpaq 1 old
Test-Content old/data/info.txt out1/data/info.txt
Test-Ref $zpaq archive.zpaq out3
Test-Content data/info.txt out3/data/info.txt
if((Invoke-FmCheck --search archive.zpaq second) -ne 'data/info.txt'){throw 'search'}
Invoke-FmCheck --delete archive.zpaq data/info.txt
if((Invoke-FmCheck --list archive.zpaq) -contains 'data/info.txt'){throw 'delete'}
Invoke-FmCheck --restore archive.zpaq 1
Test-Ref $zpaq archive.zpaq restored
Test-Content out1/data/info.txt restored/data/info.txt
Invoke-FmCheck --history archive.zpaq
"History and mixed codecs OK"
Invoke-FmCheck --set MultiPartDigits=3
$all=[IO.File]::ReadAllBytes("$work/archive.zpaq")
[IO.File]::WriteAllBytes("$work/part001.zpaq",$all[0..798])
[IO.File]::WriteAllBytes("$work/part002.zpaq",$all[799..($all.Length-1)])
Invoke-FmCheck --extract part001.zpaq joined
Test-Content data/block.bin joined/data/block.bin
'Volumes OK'
$env:ZFM_PASSWORD='sample-test-11'
Invoke-FmCheck --set engine=classic CompressionLevel=1 Encrypt=1
Invoke-FmCheck --add private.zpaq data
Test-Ref $zpaq private.zpaq unlocked @('-key',$env:ZFM_PASSWORD)
Invoke-FmCheck --test private.zpaq
& $zpaq a external.zpaq data -key $env:ZFM_PASSWORD -method 1 -threads 1 *> external.log
if($LASTEXITCODE){throw 'external'}
Invoke-FmCheck --extract external.zpaq secure
Test-Content data/block.bin secure/data/block.bin
$env:ZFM_PASSWORD='wrong'
& ./zfm.exe --test private.zpaq 2>$null
if(!$LASTEXITCODE){throw 'wrong password'}
'Encryption OK'
}finally{Pop-Location}
}finally{Pop-Location;$env:ZFM_PASSWORD=$priorPassword}
