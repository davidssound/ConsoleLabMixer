# instal_xarxa.ps1 - Instal·la la xarxa d'àudio a Windows: l'ASIO CLM (ConsoleLabXarxa.dll, registrada amb regsvr32), el
# gestor (Console Lab Xarxa.exe: l'obre el tauler de l'ASIO), l'eina clmxarxa i el servei de les targetes (Console Lab
# Xarxa Servei.exe, que Windows engega en entrar), tots a C:\Program Files\Console Lab\Xarxa. clmxarxa, al PATH de l'usuari.
# Cal PowerShell com a administrador (l'ASIO es registra per a tot l'ordinador):
#   powershell -ExecutionPolicy Bypass -File tools\instal_xarxa.ps1            el de Release
#   powershell -ExecutionPolicy Bypass -File tools\instal_xarxa.ps1 Debug      el de Debug
#   powershell -ExecutionPolicy Bypass -File tools\instal_xarxa.ps1 -Treu      ho desinstal·la (la configuració queda a
#                                                                               %APPDATA%\Console Lab\Xarxa)
# Abans, tanca els programes que tinguin l'ASIO CLM obert (si no, la DLL no es pot substituir). El servei s'engega com a
# l'usuari (no com a administrador), i s'engegarà sol cada vegada que entris.
param ([string] $Config = "Release", [switch] $Treu)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $env:ProgramFiles "Console Lab\Xarxa"
$dll = Join-Path $dest "ConsoleLabXarxa.dll"
$servei = Join-Path $dest "Console Lab Xarxa Servei.exe"
$runKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
$runName = "Console Lab Xarxa Servei"

$me = [Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "Cal obrir PowerShell com a administrador (botó dret: Executa com a administrador)."
    exit 1
}

function Regsvr ([string[]] $arguments) {
    $p = Start-Process -FilePath "regsvr32.exe" -ArgumentList $arguments -Wait -PassThru
    return $p.ExitCode
}

# El servei, aturat (el tornarem a engegar)
Get-Process -Name "Console Lab Xarxa Servei" -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300

if ($Treu) {
    if (Test-Path $dll) { [void] (Regsvr @("/s", "/u", "`"$dll`"")) }
    Remove-ItemProperty -Path $runKey -Name $runName -ErrorAction SilentlyContinue
    Remove-Item -Recurse -Force $dest -ErrorAction SilentlyContinue
    $path = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($path) {
        $kept = ($path -split ";") | Where-Object { $_ -and $_ -ne $dest }
        [Environment]::SetEnvironmentVariable("Path", ($kept -join ";"), "User")
    }
    Write-Host "L'ASIO CLM, el gestor i el servei, fora."
    exit 0
}

$out = Join-Path $root "build\ConsoleLabMixer_artefacts\$Config"
$files = @("ConsoleLabXarxa.dll", "clmxarxa.exe", "Console Lab Xarxa.exe", "Console Lab Xarxa Servei.exe")
foreach ($f in $files) {
    if (-not (Test-Path (Join-Path $out $f))) {
        Write-Host "No trobo $f a $out : compila-ho primer (cmake --build build --config $Config)"
        exit 1
    }
}
New-Item -ItemType Directory -Force -Path $dest | Out-Null
try {
    foreach ($f in $files) { Copy-Item -Force (Join-Path $out $f) $dest }
} catch {
    Write-Host "No es pot copiar: algun programa té l'ASIO CLM obert? Tanca'l i torna-ho a provar. ($_)"
    exit 1
}
$code = Regsvr @("/s", "`"$dll`"")
if ($code -ne 0) {
    Write-Host "regsvr32 no ha pogut registrar l'ASIO (error $code)."
    exit 1
}
Set-ItemProperty -Path $runKey -Name $runName -Value "`"$servei`""
$path = [Environment]::GetEnvironmentVariable("Path", "User")
if (-not $path) { $path = "" }
if (($path -split ";") -notcontains $dest) {
    [Environment]::SetEnvironmentVariable("Path", (($path.TrimEnd(";") + ";" + $dest).TrimStart(";")), "User")
}
# (l'explorador l'engega com a l'usuari, no com a administrador)
Start-Process -FilePath "explorer.exe" -ArgumentList "`"$servei`""
Write-Host "ASIO CLM instal·lat ($Config), a $dest."
Write-Host "Servei de les targetes engegat (s'engegarà sol cada vegada que entris)."
Write-Host "L'eina clmxarxa, al PATH (obre un terminal nou). Prova: clmxarxa prova"
