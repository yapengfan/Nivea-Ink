@echo off
setlocal
if "%~1"=="" exit /b 2
if exist "%~1" exit /b 2
mkdir "%~1" || exit /b 1
pushd "%~1" || exit /b 1
mkdir hal soc || exit /b 1
for %%f in (hal\rtc_cntl_ll.h soc\rtc.h Arduino.h HWCDC.h esp_pm.h esp_sleep.h esp_timer.h epd_driver.h input.h loop_wake.h) do type nul >"%%f"
copy /b "%~dp0..\src\sleep_guard.cpp" . >nul || exit /b 1
copy /b "%~dp0..\src\sleep_guard.h" . >nul || exit /b 1
cl /nologo /EHsc /std:c++17 /utf-8 /I. "%~dp0pm_mock.cpp" /Fe:pm_mock.exe || exit /b 1
for %%t in (fallback nosleep reject accepted) do pm_mock.exe %%t || exit /b 1
popd
