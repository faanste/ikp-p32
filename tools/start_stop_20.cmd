@echo off
rem 20 puta pokrene simulator, master i operatera, saceka 10 s i ugasi ih (plan 8.2 i 8.3, test 5).
rem Upotreba (iz foldera repoa): tools\start_stop_20.cmd [Debug|Release]
rem Debug proverava i curenje memorije (CRT).
setlocal
set "CFG=%~1"
if "%CFG%"=="" set "CFG=Debug"
if not exist "x64\%CFG%\FunctionalTests.exe" (
    echo Nema x64\%CFG%\FunctionalTests.exe - prvo Build Solution.
    exit /b 2
)
"x64\%CFG%\FunctionalTests.exe" --start-stop 20
exit /b %ERRORLEVEL%