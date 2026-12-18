param([string]$BuildDir='out', [switch]$SkipBuild, [switch]$SkipInstaller)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$build=Join-Path $root $BuildDir
$dist=Join-Path $root 'dist'
$stage=Join-Path $build 'release-stage'
if(!((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw) -match 'project\(TrafficMonitorPlus VERSION ([0-9.]+)')){throw 'Project version missing.'}
$version=$Matches[1]
function Checked($command,$arguments){& $command @arguments;if($LASTEXITCODE -ne 0){throw "$command failed: $LASTEXITCODE"}}
function Download-Prerequisite([string]$Uri, [string]$Destination) {
 for($attempt=1; $attempt -le 4; $attempt++) {
  try {
   Invoke-WebRequest -Uri $Uri -OutFile $Destination -TimeoutSec 120 -ErrorAction Stop
   return
  } catch {
   if($attempt -eq 4){throw}
   Write-Warning "Download failed for $Uri (attempt $attempt of 4). Retrying. $($_.Exception.Message)"
   Start-Sleep -Seconds (2 * $attempt)
  }
 }
}
if(!$SkipBuild){
 Checked cmake @('-S',$root,'-B',$build,'-A','x64','-DBUILD_TESTING=ON')
 Checked cmake @('--build',$build,'--config','Release','--parallel','4')
 Checked ctest @('--test-dir',$build,'-C','Release','-LE','desktop','--output-on-failure')
}
New-Item -ItemType Directory -Path $dist,$stage -Force | Out-Null
Checked cmake @('--install',$build,'--config','Release','--prefix',$stage)
$prereq=Join-Path $stage 'prerequisites'
New-Item -ItemType Directory -Path $prereq -Force | Out-Null
$runtime=Join-Path $prereq 'vc_redist.x64.exe'
Download-Prerequisite 'https://aka.ms/vc14/vc_redist.x64.exe' $runtime
$signature=Get-AuthenticodeSignature -LiteralPath $runtime
if($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'Microsoft Corporation'){throw 'Microsoft runtime signature verification failed.'}
$pawnio=Join-Path $prereq 'PawnIO_setup.exe'
Download-Prerequisite 'https://github.com/namazso/PawnIO.Setup/releases/download/2.2.0/PawnIO_setup.exe' $pawnio
$pawnHash=(Get-FileHash -LiteralPath $pawnio -Algorithm SHA256).Hash.ToLowerInvariant()
if($pawnHash -ne '1f519a22e47187f70a1379a48ca604981c4fcf694f4e65b734aaa74a9fba3032'){throw "PawnIO_setup.exe SHA-256 mismatch: $pawnHash"}
$pawnSig=Get-AuthenticodeSignature -LiteralPath $pawnio
if($pawnSig.Status -ne 'Valid' -or $pawnSig.SignerCertificate.Subject -notmatch 'namazso'){throw 'PawnIO_setup.exe signature verification failed.'}
foreach($name in @('TrafficMonitorPlus.exe','TrafficMonitorPlus.exe.config','OpenHardwareMonitorApi.dll','LibreHardwareMonitorLib.dll','HidSharp.dll','BlackSharp.Core.dll','DiskInfoToolkit.dll','RAMSPDToolkit-NDD.dll','System.Buffers.dll','System.Memory.dll','System.Numerics.Vectors.dll','System.Runtime.CompilerServices.Unsafe.dll','System.Threading.AccessControl.dll','LICENSE','install.bat','scripts\install.ps1','prerequisites\vc_redist.x64.exe','prerequisites\PawnIO_setup.exe')){
 if(!(Test-Path -LiteralPath (Join-Path $stage $name))){throw "Release is missing $name"}
}
$zip=Join-Path $dist "TrafficMonitorPlus-$version-windows-x64.zip"
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -Force
if(!$SkipInstaller){
 $compiler=Get-Command ISCC.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -First 1
 if(!$compiler){$compiler="${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"}
 if(!(Test-Path -LiteralPath $compiler)){throw 'Inno Setup 6 is required; use the GitHub Actions release workflow.'}
 Checked $compiler @("/DAppVersion=$version","/DStageDir=$stage","/DOutputDir=$dist",(Join-Path $root 'installer\TrafficMonitorPlus.iss'))
}
Get-ChildItem -LiteralPath $dist -File | Where-Object Name -Match "^TrafficMonitorPlus-$([regex]::Escape($version)).*\.(zip|exe)$" | Sort-Object Name | Get-FileHash -Algorithm SHA256 | ForEach-Object {"$($_.Hash.ToLowerInvariant())  $(Split-Path -Leaf $_.Path)"} | Set-Content (Join-Path $dist 'SHA256SUMS.txt')
Write-Output "Release packages ready in $dist"
