@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
set "src=%~dp0..\src"
if not "%~2"=="" set "src=%~2"
cl /nologo /EHsc /std:c++17 /utf-8 /I"%~dp0..\src" "%~dp0energy_tests.cpp" /Fe:energy.exe || exit /b 1
energy.exe || exit /b 1
cl /nologo /EHsc /std:c++17 /utf-8 /I"%src%" /I"%~dp0..\src" /I"%~dp0power_mock" /I"%~dp0mock" "%~dp0power_workload.cpp" "%src%\power_manager.cpp" /Fe:workload.exe || exit /b 1
workload.exe
set "result=%errorlevel%"
popd
exit /b %result%
