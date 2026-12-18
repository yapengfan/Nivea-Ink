@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
set "src=%~dp0..\src"
cl /nologo /EHsc /std:c++17 /utf-8 /I"%src%" "%~dp0input_capture_tests.cpp" "%src%\navigation.cpp" /Fe:input_capture_tests.exe
if errorlevel 1 exit /b 1
input_capture_tests.exe
set "result=%errorlevel%"
popd
exit /b %result%
