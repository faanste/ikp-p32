@echo off
rem Pokrece test exe 100 puta i staje na prvi pad. Test koji nekad padne = race condition.
rem Upotreba: tools\run_tests_100.cmd x64\Debug\DsTests.exe
if "%~1"=="" (
    echo Upotreba: %~nx0 putanja\do\Tests.exe
    exit /b 2
)
for /L %%i in (1,1,100) do (
    "%~1" > nul
    if errorlevel 1 (
        echo Pad u pokretanju %%i. Ponovo pokreni rucno da vidis koji test pada.
        exit /b 1
    )
)
echo Svih 100 pokretanja proslo.
exit /b 0