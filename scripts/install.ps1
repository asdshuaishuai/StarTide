# install.ps1 - the Windows half of the classic installer.
#
#   .\install.ps1                 install the engine and wire the agents up
#   .\install.ps1 -Prefix DIR     put the engine in DIR\bin
#   .\install.ps1 -NoAgent        install only; leave the agents alone
#   .\install.ps1 -Uninstall      take it back out
#
param(
    [string]$Prefix = "$env:LOCALAPPDATA\Programs\skillctl",
    [switch]$NoAgent,
    [switch]$Uninstall
)

$ErrorActionPreference = "Stop"

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$binary = Join-Path $here "bin\skillctl.exe"
if (-not (Test-Path $binary)) {
    Write-Error "install.ps1: no engine at $binary"
    exit 1
}

$shared = Join-Path $env:USERPROFILE ".agents\skills"
$skillDir = Join-Path $shared "skill-router"

if ($Uninstall) {
    & $binary agent-first --remove | Out-Null
    if (Test-Path $skillDir) {
        Remove-Item -Recurse -Force $skillDir
        Write-Host "removed $skillDir"
    }
    $installed = Join-Path $Prefix "bin\skillctl.exe"
    if (Test-Path $installed) {
        Remove-Item -Force $installed
        Write-Host "removed $installed"
    }
    Write-Host "run 'skillctl link' to give the agents their full skills view back"
    exit 0
}

New-Item -ItemType Directory -Force -Path (Join-Path $Prefix "bin") | Out-Null
Copy-Item $binary (Join-Path $Prefix "bin\skillctl.exe") -Force
Write-Host "installed $(Join-Path $Prefix 'bin\skillctl.exe')"

New-Item -ItemType Directory -Force -Path $shared | Out-Null
if (Test-Path $skillDir) { Remove-Item -Recurse -Force $skillDir }
New-Item -ItemType Directory -Force -Path (Join-Path $skillDir "scripts") | Out-Null
Copy-Item (Join-Path $here "skills\skill-router\SKILL.md") (Join-Path $skillDir "SKILL.md") -Force
Copy-Item (Join-Path $here "skills\skill-router\scripts\skillctl-route.sh") `
          (Join-Path $skillDir "scripts\skillctl-route.sh") -Force
Write-Host "installed $skillDir"

$pathDirs = $env:PATH -split ';'
if ($pathDirs -notcontains (Join-Path $Prefix "bin")) {
    Write-Host ""
    Write-Host "note: $(Join-Path $Prefix 'bin') is not on your PATH."
    Write-Host "      add it with:"
    Write-Host "        setx PATH `"$(Join-Path $Prefix 'bin');%PATH%`""
}

if ($NoAgent) {
    Write-Host ""
    Write-Host "the agents were left alone. Run 'skillctl agent-first' when you want"
    Write-Host "the router to be their first move."
    exit 0
}

Write-Host ""
Write-Host "making the router the agents' first move..."
& (Join-Path $Prefix "bin\skillctl.exe") agent-first
