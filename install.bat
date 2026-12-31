@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"

set "FROM_BUILD=0"
if /i "%~1"=="--from-build" set "FROM_BUILD=1"

if "%FROM_BUILD%"=="0" (
    title KASTCITY - Hizli Kurucu ^(Derlemeden Kur^)
    echo ==========================================================
    echo   KASTCITY - Hizli Kurucu  ^(KastCity.asi + ViceHook.dll^)
    echo ==========================================================
    echo.
)

if not exist "%~dp0KastCity.asi" (
    echo [UYARI] Bu klasorde hazir KastCity.asi bulunamadi!
    if exist "%~dp0build.bat" (
        echo.
        set "RUNB="
        set /p "RUNB=Simdi build.bat ile derleyip kuralim mi? (E/H): "
        if /i "!RUNB!"=="E" (
            call "%~dp0build.bat"
            endlocal
            exit /b 0
        )
    ) else (
        echo Lutfen once build.bat calistirin veya hazir KastCity.asi dosyasini bu klasore koyun.
    )
    goto :finish
)

if "%FROM_BUILD%"=="0" if exist "%~dp0build.bat" (
    echo  Hazir KastCity.asi bulundu. Nasil devam edelim?
    echo.
    echo    [1]  Hazir dosyayi direkt yukle  ^(Enter^)
    echo    [2]  Tekrar derleyip kur         ^(build.bat^)
    echo    [0]  Iptal
    echo.
    set "MODE_CH="
    set /p "MODE_CH=Seciminiz (1 / 2 / 0): "
    if "!MODE_CH!"=="0" (
        echo [BILGI] Kurulum iptal edildi.
        goto :finish
    )
    if "!MODE_CH!"=="2" (
        echo.
        call "%~dp0build.bat"
        endlocal
        exit /b 0
    )
    echo.
)

if not exist "%~dp0KastCity" (
    if exist "%~dp0data" (
        mkdir "%~dp0KastCity" >nul 2>&1
        xcopy /e /i /q /y "%~dp0data" "%~dp0KastCity" >nul 2>&1
    )
)

set "SELFDIR=%~dp0"
if "!SELFDIR:~-1!"=="\" set "SELFDIR=!SELFDIR:~0,-1!"
set "LASTFILE=%~dp0.last_install.txt"
set "LASTDIR="
if exist "!LASTFILE!" (
    set /p LASTDIR=<"!LASTFILE!"
)
if defined LASTDIR (
    if "!LASTDIR:~-1!"=="\" set "LASTDIR=!LASTDIR:~0,-1!"
    if not exist "!LASTDIR!" set "LASTDIR="
)

if not defined LASTDIR goto :scan_mode

echo ==========================================================
echo   HIZLI KURULUM  ^(Son Kullanilan Klasor^)
echo ==========================================================
echo.
echo   Hedef: !LASTDIR!
echo.
echo   [Enter] Direkt bu klasore kur
echo   [T]     Oyun/Vodka klasorlerini tara veya baska klasor sec
if exist "!LASTDIR!\KastCity.asi.bak" (
    echo   [G]     Onceki KastCity.asi yedegine geri don ^(.bak^)
)
echo   [0]     Iptal
echo.
set "QCHOICE="
set /p "QCHOICE=Seciminiz (Enter / T / G / 0): "
if not defined QCHOICE (
    call :install_to "!LASTDIR!"
    goto :finish
)
if "!QCHOICE!"=="0" (
    echo [BILGI] Kurulum iptal edildi.
    goto :finish
)
if /i "!QCHOICE!"=="T" goto :scan_mode
if /i "!QCHOICE!"=="G" (
    call :rollback_dir "!LASTDIR!"
    goto :finish
)
set "CHOICE=!QCHOICE!"
set "COUNT=0"
goto :resolve_choice

:scan_mode
set "COUNT=0"
echo Mevcut oyun/launcher klasorleri taraniyor...
for /f "usebackq delims=" %%D in (`powershell -NoProfile -Command "$targets = @('vodka*.exe','tequila*.exe','suspect*.exe','VIctory-Suspect*.exe','larp*.exe','darner*.exe','MiniXS*.exe','bandaid*.exe','shadder*.exe','GTA6*.exe'); $deepRoots = @([Environment]::GetFolderPath('Desktop'), ([Environment]::GetFolderPath('UserProfile') + '\Downloads'), [Environment]::GetFolderPath('MyDocuments')); if ($env:OneDrive) { $deepRoots += ($env:OneDrive + '\Desktop'); $deepRoots += ($env:OneDrive + '\Downloads') }; $shallowRoots = @($env:LOCALAPPDATA, [Environment]::GetFolderPath('UserProfile')); Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Root -match '^[A-Z]:\\$' } | ForEach-Object { $shallowRoots += $_.Root; $deepRoots += ($_.Root + 'Games'); $deepRoots += ($_.Root + 'Oyunlar'); $deepRoots += ($_.Root + 'Oyun') }; $isOwn = { param($p) $cur = $p.TrimEnd('\'); while ($cur) { if ((Test-Path (Join-Path $cur 'build.bat')) -or (Test-Path (Join-Path $cur 'release.bat')) -or (Test-Path (Join-Path $cur 'install.bat')) -or (Test-Path (Join-Path $cur 'OKU_BENI.txt')) -or (Test-Path (Join-Path $cur 'release_stage'))) { return $true }; $par = Split-Path $cur -Parent; if (-not $par -or $par -eq $cur) { break }; $cur = $par }; return $false }; $found = New-Object System.Collections.Generic.List[string]; $addCand = { param($d) $d = $d.TrimEnd('\'); if ($d -match '\\(cargo|target|Windows|WinSxS|\$Recycle\.Bin|node_modules|release_stage)($|\\)') { return }; if (& $isOwn $d) { return }; if ($d -imatch '\\runtime\\bin$') { $d = Split-Path (Split-Path $d -Parent) -Parent } elseif ((Split-Path $d -Leaf) -imatch '^(bin|native)$') { $d = Split-Path $d -Parent }; if (-not $d -or (& $isOwn $d)) { return }; $m = if ((Split-Path $d -Leaf) -ieq 'mods') { $d } else { Join-Path $d 'mods' }; if (-not ($found | Where-Object { $_ -ieq $m })) { $found.Add($m) } }; if ($env:LOCALAPPDATA) { $susMods = Join-Path $env:LOCALAPPDATA 'Suspect\mods'; if (Test-Path $susMods) { & $addCand $susMods } }; $scan = { param($roots, $depth) foreach ($r in ($roots | Select-Object -Unique)) { if (-not (Test-Path $r)) { continue }; foreach ($t in $targets) { Get-ChildItem -Path $r -Filter $t -File -Depth $depth -ErrorAction SilentlyContinue | ForEach-Object { & $addCand $_.DirectoryName } } } }; & $scan $deepRoots 4; & $scan $shallowRoots 2; $found | ForEach-Object { Write-Output $_ }"`) do (
    set "CAND=%%D"
    if "!CAND:~-1!"=="\" set "CAND=!CAND:~0,-1!"
    set "DUP=0"
    if /i "!CAND!"=="!SELFDIR!" set "DUP=1"
    for /l %%I in (1,1,!COUNT!) do (
        if /i "!DIR_%%I!"=="!CAND!" set "DUP=1"
    )
    if "!DUP!"=="0" (
        set /a COUNT+=1
        set "DIR_!COUNT!=!CAND!"
    )
)

echo.
echo ==========================================================
echo   KURULUM DIZINI SECIMI  ^(KastCity.asi + ViceHook.dll^)
echo ==========================================================
if !COUNT! GTR 0 (
    echo.
    echo  Bilgisayarda bulunan oyun / mods klasorleri:
    echo.
    for /l %%I in (1,1,!COUNT!) do (
        echo    [%%I]  !DIR_%%I!
    )
    echo.
    echo  --------------------------------------------------------
    echo   NE YAPMAK ISTERSINIZ?
    echo     * Tek bir klasore kurmak icin numarasini yazin  ^(ornek: 1^)
    if !COUNT! GTR 1 (
        echo     * Yukaridaki TUM klasorlere birden kurmak icin  H  yazin
    )
    echo     * Baska bir klasor icin yolu surukleyin veya klasor adini yazin ^(ornek: vodka^)
    echo     * Kurulumu atlamak icin  0  yazin veya bos Enter'a basin
    echo  --------------------------------------------------------
    echo.
    set "CHOICE="
    set /p "CHOICE=Seciminiz (1-!COUNT! / H / Klasor adi veya yolu / 0): "
) else (
    echo.
    echo  [BILGI] Otomatik oyun/launcher klasoru bulunamadi.
    echo  Klasoru bu pencereye surukleyin veya klasor adini yazin ^(ornek: vodka^).
    echo  ^(Kurulumu atlamak icin bos birakip Enter'a basin^)
    echo.
    set "CHOICE="
    set /p "CHOICE=Klasor adi veya yolu: "
)

:resolve_choice
if not defined CHOICE (
    echo [BILGI] Kurulum atlandi. KastCity.asi, ViceHook.dll ve KastCity\ klasorunu elle kopyalayabilirsiniz.
    goto :finish
)

set "CHOICE=!CHOICE:"=!"
if "!CHOICE!"=="0" (
    echo [BILGI] Kurulum atlandi. KastCity.asi, ViceHook.dll ve KastCity\ klasorunu elle kopyalayabilirsiniz.
    goto :finish
)

if /i "!CHOICE!"=="H" (
    if !COUNT! GTR 0 (
        echo.
        echo Tum bulunan klasorlere kuruluyor...
        for /l %%I in (1,1,!COUNT!) do (
            call :install_to "!DIR_%%I!"
        )
        goto :finish
    )
)

set "TARGET="
for /l %%I in (1,1,!COUNT!) do (
    if "!CHOICE!"=="%%I" set "TARGET=!DIR_%%I!"
)
if not defined TARGET set "TARGET=!CHOICE!"
if "!TARGET:~-1!"=="\" set "TARGET=!TARGET:~0,-1!"

if exist "!TARGET!" goto :do_install

echo.
echo "!TARGET!" adina gore klasor araniyor...
set "SEARCH_Q=!TARGET!"
set "MCOUNT=0"
for /f "usebackq delims=" %%M in (`powershell -NoProfile -Command "$q = $env:SEARCH_Q.Trim(); if (-not $q) { exit }; $deepRoots = @([Environment]::GetFolderPath('Desktop'), ([Environment]::GetFolderPath('UserProfile') + '\Downloads'), [Environment]::GetFolderPath('MyDocuments')); if ($env:OneDrive) { $deepRoots += ($env:OneDrive + '\Desktop'); $deepRoots += ($env:OneDrive + '\Downloads') }; $shallowRoots = @([Environment]::GetFolderPath('UserProfile'), $env:LOCALAPPDATA); Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Root -match '^[A-Z]:\\$' } | ForEach-Object { $shallowRoots += $_.Root; $deepRoots += ($_.Root + 'Games'); $deepRoots += ($_.Root + 'Oyunlar'); $deepRoots += ($_.Root + 'Oyun') }; $hits = New-Object System.Collections.Generic.List[string]; $scanDir = { param($roots, $depth) foreach ($r in ($roots | Select-Object -Unique)) { if (-not (Test-Path $r)) { continue }; Get-ChildItem -Path $r -Directory -Filter ('*' + $q + '*') -Depth $depth -ErrorAction SilentlyContinue | ForEach-Object { $p = $_.FullName.TrimEnd('\'); if ($p -match '\\(cargo|target|Windows|WinSxS|\$Recycle\.Bin|node_modules)($|\\)') { return }; if (Test-Path (Join-Path $p 'build.bat')) { return }; if (-not ($hits | Where-Object { $_ -ieq $p })) { $hits.Add($p) } } } }; & $scanDir $deepRoots 3; & $scanDir $shallowRoots 2; $hits | Select-Object -First 15 | ForEach-Object { Write-Output $_ }"`) do (
    set /a MCOUNT+=1
    set "MDIR_!MCOUNT!=%%M"
)
if !MCOUNT! EQU 1 (
    set "TARGET=!MDIR_1!"
    echo [BULUNDU] !TARGET!
    goto :do_install
)
if !MCOUNT! GTR 1 (
    echo.
    echo  Eslesen klasorler:
    for /l %%I in (1,1,!MCOUNT!) do (
        echo    [%%I]  !MDIR_%%I!
    )
    echo.
    set "MCHOICE="
    set /p "MCHOICE=Hangisine kurulsun? (1-!MCOUNT! / 0=iptal): "
    set "TARGET="
    for /l %%I in (1,1,!MCOUNT!) do (
        if "!MCHOICE!"=="%%I" set "TARGET=!MDIR_%%I!"
    )
    if not defined TARGET (
        echo [BILGI] Kurulum iptal edildi.
        goto :finish
    )
    goto :do_install
)
echo [HATA] Belirtilen klasor bulunamadi: !TARGET!
goto :finish

:do_install
call :install_to "!TARGET!"
goto :finish

:check_game_running
set "RUNNING_PROCS="
for /f "usebackq delims=" %%P in (`powershell -NoProfile -Command "$p = Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(GTA6|vodka.*|tequila.*|suspect.*|VIctory-Suspect.*|larp.*|darner.*|MiniXS.*|bandaid.*|shadder.*)$' } | Select-Object -ExpandProperty ProcessName -Unique; if ($p) { $p -join ', ' }"`) do set "RUNNING_PROCS=%%P"
if not defined RUNNING_PROCS exit /b 0
echo.
echo [UYARI] Oyun/launcher su an acik: !RUNNING_PROCS!
echo         Acikken kopyalama engellenebilir.
set "GACT="
set /p "GACT=Ne yapalim? [K] Oyunu kapat ve kur / [D] Yine de dene / [I] Iptal: "
if /i "!GACT!"=="I" exit /b 1
if /i "!GACT!"=="K" (
    powershell -NoProfile -Command "Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(GTA6|vodka.*|tequila.*|suspect.*|VIctory-Suspect.*|larp.*|darner.*|MiniXS.*|bandaid.*|shadder.*)$' } | Stop-Process -Force -ErrorAction SilentlyContinue; Start-Sleep -Milliseconds 900"
    echo [BILGI] Oyun/launcher kapatildi.
)
exit /b 0

:rollback_dir
set "RBDIR=%~1"
if not exist "%RBDIR%\KastCity.asi.bak" (
    echo [HATA] Yedek bulunamadi: %RBDIR%\KastCity.asi.bak
    exit /b 0
)
call :check_game_running
if errorlevel 1 (
    echo [BILGI] Geri alma iptal edildi.
    exit /b 0
)
copy /y "%RBDIR%\KastCity.asi.bak" "%RBDIR%\KastCity.asi" >nul 2>&1
if errorlevel 1 (
    echo [HATA] Yedek geri yuklenemedi ^(oyun acik olabilir^): %RBDIR%
) else (
    echo [BASARILI] Onceki KastCity.asi yedegi geri yuklendi: %RBDIR%\KastCity.asi
)
exit /b 0

:install_to
set "GAMEDIR=%~1"
if "%GAMEDIR:~-1%"=="\" set "GAMEDIR=%GAMEDIR:~0,-1%"
if /i "%GAMEDIR:~-12%"=="\runtime\bin" (
    for %%P in ("%GAMEDIR%\..\..") do set "GAMEDIR=%%~fP"
) else if /i "%GAMEDIR:~-4%"=="\bin" (
    for %%P in ("%GAMEDIR%\..") do set "GAMEDIR=%%~fP"
) else if /i "%GAMEDIR:~-7%"=="\native" (
    for %%P in ("%GAMEDIR%\..") do set "GAMEDIR=%%~fP"
)
set "ROOTDIR=%GAMEDIR%"
set "MODSDIR=%GAMEDIR%\mods"
if /i "%GAMEDIR:~-5%"=="\mods" (
    set "MODSDIR=%GAMEDIR%"
    for %%P in ("%GAMEDIR%\..") do set "ROOTDIR=%%~fP"
)

call :check_game_running
if errorlevel 1 (
    echo [BILGI] Kurulum iptal edildi.
    exit /b 0
)

if not exist "%MODSDIR%" mkdir "%MODSDIR%"

if exist "%MODSDIR%\KastCity.asi" (
    copy /y "%MODSDIR%\KastCity.asi" "%MODSDIR%\KastCity.asi.bak" >nul 2>&1
)

copy /y "%~dp0KastCity.asi" "%MODSDIR%\KastCity.asi" >nul
if errorlevel 1 (
    echo [HATA] KastCity.asi kopyalanamadi ^(oyun acik olabilir^): %MODSDIR%
    exit /b 0
)

if not exist "%MODSDIR%\KastCity" mkdir "%MODSDIR%\KastCity"
if exist "%~dp0KastCity" (
    xcopy /e /i /q /y "%~dp0KastCity" "%MODSDIR%\KastCity" >nul
)

if exist "%~dp0ViceHook.dll" (
    if exist "%MODSDIR%\ViceHook.dll" (
        fc /b "%~dp0ViceHook.dll" "%MODSDIR%\ViceHook.dll" >nul 2>&1
        if errorlevel 1 (
            copy /y "%~dp0ViceHook.dll" "%MODSDIR%\ViceHook.dll" >nul 2>&1
            if errorlevel 1 (
                echo [UYARI] ViceHook.dll guncellenemedi ^(oyun acik olabilir^): %MODSDIR%
            ) else (
                echo [BASARILI] ViceHook.dll farkliydi, guncellendi: %MODSDIR%\ViceHook.dll
            )
        ) else (
            echo [BILGI] ViceHook.dll zaten ayni ^(guncel^): %MODSDIR%\ViceHook.dll
        )
    ) else (
        copy /y "%~dp0ViceHook.dll" "%MODSDIR%\ViceHook.dll" >nul 2>&1
        if errorlevel 1 (
            echo [UYARI] ViceHook.dll kopyalanamadi ^(oyun acik olabilir^): %MODSDIR%
        ) else (
            echo [BASARILI] ViceHook.dll kuruldu: %MODSDIR%\ViceHook.dll
        )
    )
) else (
    echo [UYARI] Pakette ViceHook.dll bulunamadi: %~dp0ViceHook.dll
)
if exist "%ROOTDIR%\ViceHook.dll" (
    if /i not "%ROOTDIR%"=="%MODSDIR%" (
        echo [UYARI] Ust klasorde eski ViceHook.dll bulundu: %ROOTDIR%\ViceHook.dll
        echo         Cift yukleme olmamasi icin ust klasordekini silebilirsiniz.
    )
)

> "%~dp0.last_install.txt" echo %MODSDIR%
echo [BASARILI] KastCity kuruldu: %MODSDIR%
exit /b 0

:finish
if "%FROM_BUILD%"=="0" (
    echo.
    pause
)
endlocal
exit /b 0
