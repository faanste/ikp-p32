@echo off
rem UMDH merenje curenja za sva tri programa (plan 8.2 i 8.3, test 6).
rem Pokrenuti iz foldera repoa, u prozoru "Run as administrator".
rem Upotreba: tools\umdh.cmd [minuta]      (podrazumevano 10)
setlocal
set "MIN=%~1"
if "%MIN%"=="" set "MIN=10"

net session >nul 2>&1
if errorlevel 1 (
    echo gflags trazi administratorska prava. Otvori konzolu sa "Run as administrator".
    exit /b 2
)
set "DBG=%ProgramFiles(x86)%\Windows Kits\10\Debuggers\x64"
if not exist "%DBG%\umdh.exe" (
    echo Nema umdh.exe. Instaliraj "Debugging Tools for Windows" iz Windows SDK instalera.
    exit /b 2
)
if not exist "x64\Release\FunctionalTests.exe" (
    echo Nema x64\Release\FunctionalTests.exe - prvo Build Release x64.
    exit /b 2
)
set "UMDH_EXE=%DBG%\umdh.exe"
set "_NT_SYMBOL_PATH=%CD%\x64\Release"

for %%p in (RtuSimulator ScadaServer OperatorClient) do "%DBG%\gflags.exe" /i %%p.exe +ust >nul
"x64\Release\FunctionalTests.exe" --soak %MIN% --umdh
set RESULT=%ERRORLEVEL%
rem uvek vratiti podesavanje, i kad test padne
for %%p in (RtuSimulator ScadaServer OperatorClient) do "%DBG%\gflags.exe" /i %%p.exe -ust >nul
exit /b %RESULT%