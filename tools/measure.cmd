@echo off
rem Snima performance counter-e u docs\merenja\ime.csv, jedan uzorak u sekundi.
rem Upotreba (iz foldera repoa): tools\measure.cmd ime [sekundi]
rem Prvo pokreni programe koje meris: snimaju se samo oni koji vec rade.
rem Bez broja sekundi snima dok se ne pritisne Ctrl+C.
setlocal
if "%~1"=="" (
    echo Upotreba: %~nx0 ime [sekundi]
    exit /b 2
)
set "SAMPLES="
if not "%~2"=="" set "SAMPLES=-sc %~2"
if not exist docs\merenja mkdir docs\merenja
set "LIST=%TEMP%\p32_counters_%RANDOM%.txt"
type nul > "%LIST%"
set FOUND=0
for %%p in (ScadaServer RtuSimulator OperatorClient) do call :add %%p
if "%FOUND%"=="0" (
    echo Nijedan program ne radi, nema sta da se meri.
    del "%LIST%"
    exit /b 1
)
>>"%LIST%" echo \System\Context Switches/sec
typeperf -cf "%LIST%" -si 1 %SAMPLES% -f CSV -o "docs\merenja\%~1.csv" -y
set RESULT=%ERRORLEVEL%
del "%LIST%"
exit /b %RESULT%

:add
tasklist /nh /fi "imagename eq %1.exe" 2>nul | find /i "%1.exe" >nul
if errorlevel 1 exit /b 0
set FOUND=1
>>"%LIST%" echo \Process(%1)\%% Processor Time
>>"%LIST%" echo \Process(%1)\Private Bytes
>>"%LIST%" echo \Process(%1)\Handle Count
>>"%LIST%" echo \Process(%1)\Thread Count
>>"%LIST%" echo \Process(%1)\IO Data Bytes/sec
exit /b 0