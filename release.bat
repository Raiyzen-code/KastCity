@echo off
setlocal EnableExtensions
cd /d "%~dp0"
title KASTCITY - GitHub Release Paketleyici

set "VER=v1.1.0"
set "OUTZIP=%~dp0KastCity-%VER%-Release.zip"
set "STAGE=%~dp0release_stage"

echo ==================================================
echo   KASTCITY %VER% - Temiz Release Paketleyici
echo ==================================================
echo.

echo [1/3] Onceki derleme artiklari temizleniyor...
if exist "%~dp0build" rmdir /s /q "%~dp0build" >nul 2>&1
if exist "%~dp0KastCity.asi" del /f /q "%~dp0KastCity.asi" >nul 2>&1
if exist "%STAGE%" rmdir /s /q "%STAGE%" >nul 2>&1
if exist "%OUTZIP%" del /f /q "%OUTZIP%" >nul 2>&1

echo [2/3] build.bat ile temiz x64 Release derlemesi yapiliyor...
call "%~dp0build.bat" --build-only
if errorlevel 1 (
    echo.
    echo [HATA] Derleme basarisiz oldu! Release paketi olusturulamadi.
    pause
    exit /b 1
)

if not exist "%~dp0KastCity.asi" (
    echo [HATA] KastCity.asi olusturulamadi!
    pause
    exit /b 1
)

echo.
echo [3/3] Son kullanici dosyalari temiz klasorde toplaniyor...
mkdir "%STAGE%" >nul 2>&1
mkdir "%STAGE%\KastCity" >nul 2>&1

copy /y "%~dp0KastCity.asi" "%STAGE%\KastCity.asi" >nul
if exist "%~dp0ViceHook.dll" copy /y "%~dp0ViceHook.dll" "%STAGE%\ViceHook.dll" >nul
if exist "%~dp0install.bat" copy /y "%~dp0install.bat" "%STAGE%\install.bat" >nul
if exist "%~dp0OKU_BENI.txt" copy /y "%~dp0OKU_BENI.txt" "%STAGE%\OKU_BENI.txt" >nul
if exist "%~dp0THIRD_PARTY_NOTICES.md" copy /y "%~dp0THIRD_PARTY_NOTICES.md" "%STAGE%\THIRD_PARTY_NOTICES.md" >nul

if exist "%~dp0data" (
    xcopy /e /i /q /y "%~dp0data" "%STAGE%\KastCity" >nul
) else if exist "%~dp0KastCity" (
    xcopy /e /i /q /y "%~dp0KastCity" "%STAGE%\KastCity" >nul
)

REM WebView2Profile, settings.ini ve gecici dosyalarin pakete girmediginden emin ol
if exist "%STAGE%\KastCity\WebView2Profile" rmdir /s /q "%STAGE%\KastCity\WebView2Profile" >nul 2>&1
if exist "%STAGE%\KastCity\backup" rmdir /s /q "%STAGE%\KastCity\backup" >nul 2>&1
if exist "%STAGE%\KastCity\settings.ini" del /f /q "%STAGE%\KastCity\settings.ini" >nul 2>&1
if exist "%STAGE%\KastCity\state.ini" del /f /q "%STAGE%\KastCity\state.ini" >nul 2>&1
if exist "%STAGE%\KastCity\*.log" del /f /q "%STAGE%\KastCity\*.log" >nul 2>&1

powershell -NoProfile -Command "Compress-Archive -Path '%STAGE%\*' -DestinationPath '%OUTZIP%' -Force"
if errorlevel 1 (
    echo [HATA] Compress-Archive ile ZIP olusturulamadi!
    rmdir /s /q "%STAGE%" >nul 2>&1
    pause
    exit /b 1
)

rmdir /s /q "%STAGE%" >nul 2>&1

for /f "usebackq delims=" %%S in (`powershell -NoProfile -Command "[math]::Round((Get-Item '%OUTZIP%').Length / 1024.0, 1)"`) do set "ZIP_KB=%%S"
echo.
echo ==================================================
echo   [BASARILI] Release hazir: KastCity-%VER%-Release.zip (%ZIP_KB% KB)
echo ==================================================
pause
exit /b 0
