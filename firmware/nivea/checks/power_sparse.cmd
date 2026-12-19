@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1" || exit /b 2
pushd "%~1" || exit /b 2
set "src=%~dp0..\src"
set "disp=%src%\display.cpp"
if not "%~2"=="" set "disp=%~f2"
cl /nologo /EHsc /std:c++17 /utf-8 /I"%~dp0mock" /I"%src%" "%~dp0power_sparse_tests.cpp" "%src%\canvas.cpp" "%src%\resources.cpp" "%src%\navigation.cpp" "%src%\pages.cpp" "%disp%" "%src%\focus.cpp" "%src%\calendar_page.cpp" "%src%\gregorian_calendar.cpp" /Fe:power_sparse.exe
if errorlevel 1 exit /b 1
power_sparse.exe %3
set "result=%errorlevel%"
popd
exit /b %result%
