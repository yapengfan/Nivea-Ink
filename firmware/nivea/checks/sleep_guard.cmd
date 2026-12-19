@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
for %%s in (sleep_guard button_edges) do (
  cl /nologo /EHsc /std:c++17 /utf-8 /I"%~dp0..\src" "%~dp0%%s_tests.cpp" /Fe:%%s.exe || exit /b 1
  %%s.exe || exit /b 1
)
popd
exit /b 0
