[CmdletBinding()]
param([switch]$LocalCompiler)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $MyInvocation.MyCommand.Path
Push-Location $root
try {
  # Release builds are atomic across every supported target. There are no
  # skip-platform switches because a partial release is not publishable.
  if($LocalCompiler){
    & (Join-Path $root 'build.ps1') -Platform All -LocalCompiler
  } else {
    & (Join-Path $root 'build.ps1') -Platform All
  }
  if($LASTEXITCODE){throw 'Windows/macOS build failed'}

  & (Join-Path $root 'build-linux.ps1')
  if($LASTEXITCODE){throw 'Linux amd64/arm64 build failed'}

  & (Join-Path $root 'release-check.ps1')
  if($LASTEXITCODE){throw 'Release layout check failed'}
  Write-Host 'ZPAQ-fm CI/CD all-platform build completed.' -ForegroundColor Green
} finally { Pop-Location }
