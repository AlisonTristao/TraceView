# Installs the previous release, updates it to the new one and checks the
# version, the install folder and that TraceView comes back by itself.
# Meant for a disposable CI runner: it installs and uninstalls TraceView.
param(
    [Parameter(Mandatory = $true)] [string]$OldInstaller,
    [Parameter(Mandatory = $true)] [string]$NewInstaller,
    [Parameter(Mandatory = $true)] [string]$NewVersion,
    # Whether each version has --self-update-from (lib/updater/headlessupdate.h).
    [switch]$OldSelfUpdates,
    [switch]$NewSelfUpdates
)
$ErrorActionPreference = 'Stop'
if (-not $env:CI) { throw 'This script replaces the installed TraceView; run it on CI only.' }

$root = Join-Path $env:RUNNER_TEMP 'traceview-update'
$installDir = Join-Path $root 'TraceView app'
$exe = Join-Path $installDir 'TraceView.exe'
# An accent and an apostrophe, like a real user folder can have. Written as a
# code point so the encoding of this file doesn't matter.
$userTemp = Join-Path $root "Jo$([char]0xE3)o d'Avila"
New-Item -ItemType Directory -Force $userTemp | Out-Null
$env:TEMP = $userTemp
$env:TMP = $userTemp
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:TRACEVIEW_UPDATE_LOG = Join-Path $root 'update.log'

function Get-Registration {
    foreach ($base in 'HKLM:\SOFTWARE\WOW6432Node', 'HKLM:\SOFTWARE') {
        $key = "$base\Microsoft\Windows\CurrentVersion\Uninstall\TraceView"
        if (Test-Path $key) { return Get-Item $key }
    }
    throw 'TraceView is not registered as installed'
}

function Stop-TraceView {
    Get-Process TraceView -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep -Seconds 2
}

# The installer relaunches the app when it is done, so a new process from the
# install folder means the whole chain finished.
function Assert-Updated([string]$step) {
    $deadline = (Get-Date).AddMinutes(3)
    do {
        Start-Sleep -Seconds 2
        $app = Get-Process TraceView -ErrorAction SilentlyContinue |
            Where-Object { $_.Path -eq $exe } | Select-Object -First 1
    } while (-not $app -and (Get-Date) -lt $deadline)
    if (-not $app) {
        Get-Process | Where-Object { $_.Name -match 'TraceView|powershell' } |
            Format-Table Id, Name, Path | Out-String | Write-Host
        Get-Content $env:TRACEVIEW_UPDATE_LOG -ErrorAction SilentlyContinue | Write-Host
        throw "${step}: TraceView did not come back after the update"
    }
    $version = (Get-Registration).GetValue('DisplayVersion')
    if ($version -ne $NewVersion) { throw "${step}: registered version is $version, expected $NewVersion" }
    Start-Sleep -Seconds 15
    if ($app.HasExited) { throw "${step}: TraceView closed right after the update" }
    Write-Host "OK: $step ($version, running from $installDir)"
    Stop-TraceView
}

function Invoke-SelfUpdate {
    # Makes a skipped installation visible even when the version is the same.
    Set-ItemProperty -Path (Get-Registration).PSPath -Name DisplayVersion -Value '0.0.0'
    python (Join-Path $PSScriptRoot 'run_self_update.py') --package $NewInstaller -- $exe
    if ($LASTEXITCODE -ne 0) { throw 'The updater did not start the installer' }
}

$OldInstaller = (Resolve-Path $OldInstaller).Path
$NewInstaller = (Resolve-Path $NewInstaller).Path

$setup = Start-Process $OldInstaller -ArgumentList '/S', "/D=$installDir" -Wait -PassThru
if ($setup.ExitCode -ne 0) { throw "Previous installer exited with $($setup.ExitCode)" }
if (-not (Test-Path $exe)) { throw "Previous version was not installed at $installDir" }
Write-Host "Installed the previous version: $((Get-Registration).GetValue('DisplayVersion'))"

if ($OldSelfUpdates) {
    Invoke-SelfUpdate
} else {
    # What the previous version's updater ends up running.
    Start-Process $NewInstaller -ArgumentList '/UPDATE'
}
Assert-Updated 'previous version to new version'

if ($NewSelfUpdates) {
    Invoke-SelfUpdate
    Assert-Updated "new version's own updater"
    Get-Content $env:TRACEVIEW_UPDATE_LOG | Write-Host
}
