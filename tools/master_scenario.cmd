@echo off
rem Pokrece RtuSimulator i ScadaServer u dva prozora za scenarije iz plana 6.7.
rem Upotreba (iz foldera repoa): tools\master_scenario.cmd 1   [Debug|Release]
rem Gasenje: Ctrl+C u svakom prozoru (prvo master, pa simulator).
setlocal
set CFG=%~2
if "%CFG%"=="" set CFG=Debug
set BIN=x64\%CFG%
if not exist "%BIN%\ScadaServer.exe" (
    echo Nema %BIN%\ScadaServer.exe - prvo Build Solution.
    exit /b 2
)
set SIM=
set MST=
if "%~1"=="1" set SIM=--count 1 --rate 10& set MST=--rtu-count 1
if "%~1"=="2" set SIM=--count 10 --rate 100 --summary& set MST=--rtu-count 10
if "%~1"=="3" goto s3
if "%~1"=="4" set SIM=--count 3 --summary& set MST=--rtu-count 3
if "%~1"=="5" set SIM=--count 1 --stall-after 20 --stall-ms 5000 --summary& set MST=--rtu-count 1
if "%~1"=="6" set SIM=--count 1 --rate 2000 --buffer 64 --summary& set MST=--rtu-count 1
if "%~1"=="7" set SIM=--count 1 --rate 800 --max-events 100 --summary& set MST=--rtu-count 1
if "%~1"=="8" set SIM=--count 100 --rate 100 --summary& set MST=--rtu-count 100 --summary
if "%SIM%"=="" (
    echo Upotreba: %~nx0 broj_scenarija_1_do_8 [Debug^|Release]
    exit /b 2
)
start "RTU simulator" cmd /k %BIN%\RtuSimulator.exe %SIM%
timeout /t 1 /nobreak > nul
start "ScadaServer" cmd /k %BIN%\ScadaServer.exe %MST%
if "%~1"=="4" echo Scenario 4: posle ~10 s ugasi simulator (Ctrl+C), sacekaj 5 s, pa ga ponovo pokreni: %BIN%\RtuSimulator.exe %SIM%
exit /b 0

:s3
rem Scenario 3: master pre simulatora, simulator se pali posle 15 s
start "ScadaServer" cmd /k %BIN%\ScadaServer.exe --rtu-count 3
echo Cekam 15 s pre pokretanja simulatora (gledaj backoff 1, 2, 4, 8, 10 s u masteru)...
timeout /t 15 /nobreak > nul
start "RTU simulator" cmd /k %BIN%\RtuSimulator.exe --count 3 --summary
exit /b 0