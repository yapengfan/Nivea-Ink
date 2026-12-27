@echo off
setlocal
if "%~1"=="" exit /b 2
set "base=%~dp0"
set "src=%base%..\..\firmware\nivea\src"
set "wire=%base%..\app\build\interop"
if not exist "%wire%\5.bin" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
cl /nologo /utf-8 /std:c++17 /EHsc /I"%src%" /I"%src%\..\lib\RapidJSON\include" "%base%h716.cpp" "%src%\receiver.cpp" "%src%\sync_view.cpp" "%src%\pages.cpp" "%src%\canvas.cpp" "%src%\navigation.cpp" "%src%\resources.cpp" "%src%\calendar_page.cpp" "%src%\gregorian_calendar.cpp" /Fe:h716-music.exe
if errorlevel 1 exit /b 1
h716-music.exe "%wire%"
exit /b %errorlevel%
