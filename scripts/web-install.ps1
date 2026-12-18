[CmdletBinding()]
param(
    [string]$Version = 'latest',
    [switch]$Interactive,
    [switch]$NoLaunch,
    [switch]$VerifyOnly
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

if (-not [Environment]::Is64BitOperatingSystem) {
    throw 'TrafficMonitorPlus requires 64-bit (x64) Windows 10 1809+ or Windows 11.'
}

$repo = 'yashwantmandal26/TrafficMonitorPlus'
$apiUrl = if ($Version -eq 'latest') {
    "https://api.github.com/repos/$repo/releases/latest"
} else {
    $tag = if ($Version.StartsWith('v')) { $Version } else { "v$Version" }
    "https://api.github.com/repos/$repo/releases/tags/$tag"
}

Write-Host "Checking GitHub release ($Version)..." -ForegroundColor Cyan
$release = Invoke-RestMethod -Uri $apiUrl -Headers @{
    'User-Agent' = 'TrafficMonitorPlus-WebInstaller'
    'Accept'     = 'application/vnd.github+json'
}

$setupAsset = $release.assets | Where-Object { $_.name -like '*Setup-x64.exe' } | Select-Object -First 1
if (-not $setupAsset) {
    throw "No Setup-x64.exe asset was found in release $($release.tag_name)."
}

$sumsAsset = $release.assets | Where-Object { $_.name -eq 'SHA256SUMS.txt' } | Select-Object -First 1
if (-not $sumsAsset) {
    throw "SHA256SUMS.txt was not found in release $($release.tag_name)."
}

$tempDir = Join-Path ([IO.Path]::GetTempPath()) ("TrafficMonitorPlus-Install-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tempDir -Force | Out-Null
$setupPath = Join-Path $tempDir $setupAsset.name
$sumsPath  = Join-Path $tempDir 'SHA256SUMS.txt'

try {
    Write-Host "Downloading $($setupAsset.name) ($($release.tag_name))..." -ForegroundColor Cyan
    Invoke-WebRequest -Uri $setupAsset.browser_download_url -OutFile $setupPath -UseBasicParsing
    Invoke-WebRequest -Uri $sumsAsset.browser_download_url -OutFile $sumsPath -UseBasicParsing

    $expectedLine = Get-Content -LiteralPath $sumsPath | Where-Object { $_ -match ([regex]::Escape($setupAsset.name) + '$') } | Select-Object -First 1
    if (-not $expectedLine -or $expectedLine -notmatch '^([0-9a-fA-F]{64})\s+') {
        throw "Could not find a valid SHA-256 entry for $($setupAsset.name) in SHA256SUMS.txt."
    }

    $expectedHash = $Matches[1].ToLowerInvariant()
    $stream = [IO.File]::OpenRead($setupPath)
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try {
        $actualHash = [BitConverter]::ToString($sha256.ComputeHash($stream)).Replace('-', '').ToLowerInvariant()
    }
    finally {
        $sha256.Dispose()
        $stream.Dispose()
    }
    if ($actualHash -ne $expectedHash) {
        throw "SHA-256 verification failed for $($setupAsset.name) (expected $expectedHash, got $actualHash)."
    }
    Write-Host 'SHA-256 checksum verified.' -ForegroundColor Green

    if ($VerifyOnly) {
        Write-Host "TrafficMonitorPlus $($release.tag_name) installer verified. Setup was not started."
        return
    }

    $installerArgs = if ($Interactive) { '/NORESTART' } else { '/SILENT /SUPPRESSMSGBOXES /NORESTART' }
    Write-Host 'Running TrafficMonitorPlus installer (approve UAC prompt if shown)...' -ForegroundColor Cyan
    $proc = Start-Process -FilePath $setupPath -ArgumentList $installerArgs -Wait -PassThru
    if ($proc.ExitCode -notin @(0, 3010)) {
        throw "Installer exited with code $($proc.ExitCode)."
    }

    Write-Host "TrafficMonitorPlus $($release.tag_name) installed successfully." -ForegroundColor Green

    if (-not $Interactive -and -not $NoLaunch) {
        $programFiles = if ($env:ProgramW6432) { $env:ProgramW6432 } else { $env:ProgramFiles }
        $installedExe = Join-Path $programFiles 'TrafficMonitorPlus\TrafficMonitorPlus.exe'
        if (Test-Path -LiteralPath $installedExe) {
            Start-Process -FilePath $installedExe -WorkingDirectory (Split-Path -Parent $installedExe)
            Write-Host 'Launched TrafficMonitorPlus in the taskbar.' -ForegroundColor Green
        }
    }
}
finally {
    Remove-Item -LiteralPath $setupPath, $sumsPath -Force -ErrorAction SilentlyContinue
    if (-not (Get-ChildItem -LiteralPath $tempDir -Force | Select-Object -First 1)) {
        Remove-Item -LiteralPath $tempDir -Force -ErrorAction SilentlyContinue
    }
}
