@echo off
rem Pokrece simulator, master i operatere za scenarije iz plana 7.5.
rem Upotreba (iz foldera repoa): tools\operator_scenario.cmd 1   [Debug|Release]
rem Gasenje: Ctrl+C u svakom prozoru (prvo operateri, pa master, pa simulator).
setlocal
set CFG=%~2
if "%CFG%"=="" set CFG=Debug
set BIN=x64\%CFG%
if not exist "%BIN%\OperatorClient.exe" (
    echo Nema %BIN%\OperatorClient.exe - prvo Build Solution.
    exit /b 2
)
set SIM=--count 3 --rate 10 --summary
set MST=--rtu-count 3
if "%~1"=="4" set SIM=--count 100 --rate 100 --summary
if "%~1"=="4" set MST=--rtu-count 100 --summary
if "%~1"=="6" set MST=--rtu-count 3 --max-operators 2 --summary
for %%n in (1 2 3 4 5 6 7) do if "%~1"=="%%n" goto run
echo Upotreba: %~nx0 broj_scenarija_1_do_7 [Debug^|Release]
exit /b 2

:run
start "RTU simulator" cmd /k %BIN%\RtuSimulator.exe %SIM%
timeout /t 1 /nobreak > nul
start "ScadaServer" cmd /k %BIN%\ScadaServer.exe %MST%
timeout /t 3 /nobreak > nul
if "%~1"=="4" goto s4
start "Operater 1" cmd /k %BIN%\OperatorClient.exe
if "%~1"=="2" goto three
if "%~1"=="6" goto three
if "%~1"=="3" goto late
if "%~1"=="5" echo Scenario 5: posle ~10 s Ctrl+C u prozoru "Operater 1", pa gledaj master.
if "%~1"=="7" echo Scenario 7: posle ~10 s Ctrl+C u prozoru "RTU simulator", pa gledaj operatera.
exit /b 0

:three
start "Operater 2" cmd /k %BIN%\OperatorClient.exe
timeout /t 1 /nobreak > nul
start "Operater 3" cmd /k %BIN%\OperatorClient.exe
exit /b 0

:late
echo Cekam 15 s, pa se prikljucuje drugi operater...
timeout /t 15 /nobreak > nul
start "Operater 2" cmd /k %BIN%\OperatorClient.exe
exit /b 0

:s4
start "Operater 1" cmd /k %BIN%\OperatorClient.exe --summary
start "Operater 2 no-read" cmd /k %BIN%\OperatorClient.exe --no-read
exit /b 0
