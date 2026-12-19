@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1" mkdir "%~1"
pushd "%~1" || exit /b 2
set "fw=%~dp0..\.."
set "legacy="
if not "%~2"=="" (
    set "fw=%~f2"
    set "legacy=/DNIVEA_LEGACY_SUPPLY"
)
for %%d in (driver hal soc xtensa) do if not exist "stubs\%%d" mkdir "stubs\%%d"
for %%f in (Arduino.h driver\gpio.h driver\adc.h esp_adc_cal.h esp_attr.h esp_timer.h hal\gpio_ll.h xtensa\core-macros.h soc\adc_channel.h) do if not exist "stubs\%%f" type nul >"stubs\%%f"
cl /nologo /EHsc /std:c++17 /utf-8 /Istubs /I"%fw%\src" /I"%fw%\nivea\src" %legacy% "%~dp0panel_supply_tests.cpp" /Fe:panel_supply.exe || exit /b 1
panel_supply.exe
set "result=%errorlevel%"
popd
exit /b %result%
