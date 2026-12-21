$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

Write-Host "=== [1/4] Configurazione CMake (MSVC) ===" -ForegroundColor Cyan
cmake -S . -B build-msvc

Write-Host "=== [2/4] Compilazione Release (Core, Apps & Satelliti) ===" -ForegroundColor Cyan
cmake --build build-msvc --config Release

Write-Host "=== [3/4] Copia DLL, Satelliti e Risorse ===" -ForegroundColor Cyan
$relDir = Join-Path $PSScriptRoot "build-msvc\Release"
$satSrc = Join-Path $PSScriptRoot "build-msvc\satellites"
$satDst = Join-Path $relDir "satellites"
$distDir = Join-Path $PSScriptRoot "dist_win"

New-Item -ItemType Directory -Force -Path $satDst, $distDir | Out-Null

$glfwDll = if (Test-Path "$PSScriptRoot\third_party\glfw-3.4.bin.WIN64\lib-vc2022\glfw3.dll") { "$PSScriptRoot\third_party\glfw-3.4.bin.WIN64\lib-vc2022\glfw3.dll" } else { "W:\Tools\glfw-3.4.bin.WIN64\lib-vc2022\glfw3.dll" }
if (Test-Path $glfwDll) {
    Copy-Item $glfwDll $relDir -Force
} else {
    Write-Warning "glfw3.dll non trovata in $glfwDll"
}

if (Test-Path "$satSrc\*.exe") {
    Copy-Item "$satSrc\*.exe" $satDst -Force
}

Copy-Item "$PSScriptRoot\config.ini", "$PSScriptRoot\osw_bridge.ini" $relDir -Force
foreach ($dir in @("lang", "web", "wheel_profiles", "dashboards", "overlays", "resources")) {
    $srcPath = Join-Path $PSScriptRoot $dir
    if (Test-Path $srcPath) {
        Copy-Item $srcPath $relDir -Recurse -Force
    }
}

Write-Host "=== [4/4] Generazione Installer Windows (.exe) ===" -ForegroundColor Cyan
$iscc = @(
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not $iscc) {
    throw "Inno Setup 6 (ISCC.exe) non trovato! Installalo con: winget install JRSoftware.InnoSetup"
}

& $iscc (Join-Path $PSScriptRoot "installer_win.iss")

Write-Host "`n[OK] Build e Installer completati con successo in: $distDir" -ForegroundColor Green