@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
set "src=%~dp0..\src"
cl /nologo /EHsc /std:c++17 /utf-8 /I"%src%" /I"%~dp0mock" /I"%~dp0rtc_mock" "%~dp0rtc_clock_tests.cpp" "%src%\services.cpp" "%src%\gregorian_calendar.cpp" /Fe:rtc_clock_tests.exe
if errorlevel 1 exit /b 1
rtc_clock_tests.exe
exit /b %errorlevel%
