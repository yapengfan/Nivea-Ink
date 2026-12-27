@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
set "src=%~dp0..\src"
cl /nologo /EHsc /std:c++17 /utf-8 /I"%~dp0mock" /I"%src%" "%~dp0host.cpp" "%src%\canvas.cpp" "%src%\resources.cpp" "%src%\navigation.cpp" "%src%\pages.cpp" "%src%\display.cpp" "%src%\main.cpp" "%src%\focus.cpp" "%src%\calendar_page.cpp" "%src%\gregorian_calendar.cpp" /I"%~dp0..\lib\RapidJSON\include" "%src%\receiver.cpp" "%src%\sync_view.cpp" /Fe:host.exe
if errorlevel 1 exit /b 1
if "%~2"=="--overview-quota" (
    host.exe --overview-quota .
) else if "%~2"=="--news-check" (
    host.exe --news-check . "%~3"
) else (
    host.exe .
)
set "result=%errorlevel%"
popd
exit /b %result%
