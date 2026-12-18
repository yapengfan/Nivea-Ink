@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
set "src=%~dp0..\src"
cl /nologo /EHsc /std:c++17 /utf-8 /I"%src%" /I"%~dp0power_mock" /I"%~dp0mock" "%~dp0power_tests.cpp" "%src%\power_manager.cpp" /Fe:power_tests.exe
if errorlevel 1 exit /b 1
power_tests.exe
set "result=%errorlevel%"
popd
exit /b %result%
