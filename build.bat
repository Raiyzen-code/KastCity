@echo off
setlocal EnableExtensions
cd /d "%~dp0"
title KASTCITY - Derleyici ve Otomatik Kurucu

set "LOG=%~dp0build.log"
(call ) 2>nul > "%LOG%"
if errorlevel 1 (
    set "LOG=%~dp0build_son.log"
    (call ) 2>nul > "%LOG%"
)

echo ==================================================
echo   KASTCITY - Modunuz hazirlaniyor, lutfen bekleyin
echo ==================================================
echo.

set "T_START="
for /f "usebackq delims=" %%T in (`powershell -NoProfile -Command "[DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()"`) do set "T_START=%%T"

call :run_build > "%LOG%" 2>&1
if errorlevel 1 (
    if not exist "build" mkdir build >nul 2>&1
    copy /y "%LOG%" "build\last_error.log" >nul 2>&1
    echo.
    echo [HATA] Derleme sirasinda sorun olustu! ^(Kaydedildi: build\last_error.log^)
    echo --------------------------------------------------
    type "%LOG%"
    echo --------------------------------------------------
    pause
    exit /b 1
)

if exist "build\last_error.log" del /f /q "build\last_error.log" >nul 2>&1

set "BUILD_SUMMARY="
for /f "usebackq delims=" %%S in (`powershell -NoProfile -Command "$s = if ($env:T_START) { [double]$env:T_START } else { 0 }; $e = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds(); $sec = if ($s -gt 0) { [math]::Round(($e - $s) / 1000.0, 1) } else { 0 }; $kb = if (Test-Path 'KastCity.asi') { [math]::Round((Get-Item 'KastCity.asi').Length / 1024.0, 0) } else { 0 }; Write-Output ('Derleme suresi: ' + $sec + ' sn - KastCity.asi: ' + $kb + ' KB')"`) do set "BUILD_SUMMARY=%%S"
if defined BUILD_SUMMARY echo [OK] %BUILD_SUMMARY%

if /i "%~1"=="--build-only" (
    exit /b 0
)

echo.
echo [4/4] Kurulum baslatiliyor...
if exist "%~dp0install.bat" (
    call "%~dp0install.bat" --from-build
) else (
    echo [UYARI] install.bat bulunamadi. KastCity.asi, ViceHook.dll ve KastCity\ klasorunu mods\ icine kopyalayabilirsiniz.
)

echo.
echo ==================================================
echo   ISLEM TAMAMLANDI! Detaylar: build.log
echo ==================================================
pause
exit /b 0

:run_build
echo [KastCity] Derleme basladi: %DATE% %TIME%

echo [1/4] Visual Studio x64 ortami yukleniyor... > CON
echo [KastCity] Visual Studio x64 ortami araniyor...

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo HATA: vswhere.exe bulunamadi. Visual Studio 2019/2022 veya Build Tools kurulu olmali.
    exit /b 1
)

set "VSINSTALL="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"

if "%VSINSTALL%"=="" (
    echo HATA: x64 C++ derleme araclari bulunan bir Visual Studio kurulumu tespit edilemedi.
    exit /b 1
)

call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 (
    echo HATA: vcvars64.bat yuklenemedi.
    exit /b 1
)

if exist "KastCity.asi" (
    del /f /q "KastCity.asi" >nul 2>&1
    if exist "KastCity.asi" (
        echo HATA: KastCity.asi su an oyun tarafindan kullaniliyor! Lutfen oyunu kapatin.
        exit /b 1
    )
)

if not exist "build" mkdir build
echo [KastCity] ViceHook.lib olusturuluyor...
lib.exe /nologo /def:sdk\vicehook\ViceHook.def /out:build\ViceHook.lib /machine:x64
if errorlevel 1 (
    echo HATA: ViceHook.lib olusturulamadi.
    exit /b 1
)

echo [2/4] Tum moduller derleniyor (KastCity.asi)... > CON
echo [KastCity] Tum moduller derleniyor (x64 Release, C++17)...
cl.exe /nologo /MP /LD /O2 /MT /EHsc /std:c++17 /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /Isrc /Iinclude /Isdk\vicehook\inc /Fo:build\ src\*.cpp build\ViceHook.lib user32.lib kernel32.lib gdi32.lib shell32.lib ole32.lib hid.lib setupapi.lib xinput.lib winhttp.lib winmm.lib dxgi.lib /Fe:KastCity.asi /link /IMPLIB:build\KastCity.lib
if errorlevel 1 (
    echo HATA: Derleme basarisiz oldu.
    exit /b 1
)

echo [3/4] KastCity veri dosyalari hazirlaniyor... > CON
if not exist "KastCity" mkdir KastCity
xcopy /e /i /q /y data KastCity
echo BASARILI: Derleme tamamlandi!
exit /b 0

REM KastCity v1.1.0
