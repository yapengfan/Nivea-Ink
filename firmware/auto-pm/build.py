"""Experimental H716 automatic PM build. Does not touch the board or the installed Arduino toolchain."""
import argparse
import shutil
import os
import subprocess
from pathlib import Path
import re
from prepare import check_idf

ap = argparse.ArgumentParser()
ap.add_argument('--sdk', type=Path, required=True, help='Directory containing idf/ and py/ (Windows virtualenv)')
ap.add_argument('--firmware', type=Path, required=True)
ap.add_argument('--nimble', type=Path, required=True, help='NimBLE-Arduino 1.4.3 directory')
ap.add_argument('--output', type=Path, required=True, help='New short ASCII path, not in the source tree')
ap.add_argument('--platformio', type=Path, default=Path.home() / '.platformio')
a = ap.parse_args()
kit, fw, nim, out, pio = [p.resolve() for p in (a.sdk, a.firmware, a.nimble, a.output, a.platformio)]
spec = Path(__file__).resolve().parent
idf = kit/'idf'
scripts = kit/'py/Scripts'
cmtools = kit/'py/Lib/site-packages/cmake/data/bin'
xt = pio/'packages/toolchain-xtensa-esp32s3/bin'
arduino = pio/'packages/framework-arduinoespressif32'
libs = fw/'repro-libdeps'
proj = out/'project'
comp = proj/'main'
build = out/'build'
check_idf(idf)
if 'version=1.4.3' not in (nim/'library.properties').read_text():
    raise RuntimeError('NimBLE-Arduino 1.4.3 is required')
if '3.20017.241212' not in (arduino/'package.json').read_text():
    raise RuntimeError('Use the validated Arduino-ESP32 2.0.17 PlatformIO package')
if '2021r2-patch5' not in (xt.parent/'package.json').read_text():
    raise RuntimeError('Use the 2021r2-patch5 Xtensa ESP32-S3 PlatformIO toolchain')
out.mkdir(parents=True, exist_ok=False)
comp.mkdir(parents=True)
shutil.copyfile(spec/'CMakeLists.txt',proj/'CMakeLists.txt')
shutil.copyfile(spec/'main.cmake',comp/'CMakeLists.txt')
shutil.copyfile(arduino/'Kconfig.projbuild',comp/'Kconfig.projbuild')
shutil.copyfile(arduino/'tools/partitions/default_16MB.csv',proj/'partitions.csv')
inputs = {'assets':fw/'nivea/assets', 'app':fw/'nivea/src', 'device':fw/'src', 'core':arduino/'cores/esp32', 'variant':arduino/'variants/esp32s3',
          'sensor':libs/'SensorLib/src', 'button':libs/'Button2/src', 'json':libs/'ArduinoJson/src',
          'rapidjson':fw/'nivea/lib/RapidJSON/include', 'nimble':nim/'src'}
for name in ('Preferences','WiFi','Wire','SPI'):
    inputs['libs/'+name] = arduino/'libraries'/name/'src'
for dest, source in inputs.items():
    shutil.copytree(source,comp/dest)
patch = (spec/'pm.config').read_text().strip()
keys = {l.split('=')[0] for l in patch.splitlines() if l.startswith('CONFIG_')}
defaults = (arduino/'tools/sdk/esp32s3/sdkconfig').read_text().splitlines()
with (proj/'sdkconfig.defaults').open('w',encoding='utf-8',newline='\n') as f:
    for l in defaults:
        key = re.match(r'^(?:# )?(CONFIG_[A-Za-z0-9_]+)',l)
        if key and key[1] not in keys:
            f.write(l+'\n')
    f.write(patch+'\n')
env = dict(os.environ, IDF_PATH=idf.as_posix(), IDF_TARGET='esp32s3',
           IDF_TOOLS_PATH=(kit/'tools').as_posix(), IDF_SKIP_CHECK_SUBMODULES='1',
           IDF_COMPONENT_MANAGER='0', PYTHONUTF8='1',
           PATH=os.pathsep.join(map(str,(cmtools,scripts,xt,os.environ['PATH']))))
def run(*args):
    subprocess.run(list(map(str,args)),cwd=proj,env=env,check=True)
run(cmtools/'cmake.exe','-S',proj,'-B',build,'-G','Ninja','-DPYTHON='+(scripts/'python.exe').as_posix())
cfg = set((proj/'sdkconfig').read_text().splitlines())
required = {
    'CONFIG_IDF_TARGET_ESP32S3=y','CONFIG_ESPTOOLPY_FLASHMODE_QIO=y',
    'CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y','CONFIG_ESPTOOLPY_FLASHFREQ_80M=y',
    'CONFIG_PARTITION_TABLE_CUSTOM=y','CONFIG_PARTITION_TABLE_OFFSET=0x8000',
    'CONFIG_SPIRAM_MODE_OCT=y','CONFIG_SPIRAM_BOOT_INIT=y','CONFIG_SPIRAM_SPEED_80M=y',
    'CONFIG_ARDUINO_RUNNING_CORE=1','CONFIG_ARDUINO_LOOP_STACK_SIZE=8192',
    'CONFIG_AUTOSTART_ARDUINO=y','CONFIG_ESP32S3_DEFAULT_CPU_FREQ_MHZ=240',
    'CONFIG_PM_ENABLE=y','CONFIG_PM_PROFILING=y','CONFIG_FREERTOS_USE_TICKLESS_IDLE=y',
    'CONFIG_FREERTOS_HZ=1000','CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP=3',
    'CONFIG_BT_CTRL_MODEM_SLEEP=y','CONFIG_BT_CONTROLLER_ONLY=y',
    'CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL=y','CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP=y',
    'CONFIG_BT_CTRL_SLEEP_MODE_EFF=1','CONFIG_BT_CTRL_SLEEP_CLOCK_EFF=1',
}
blocked = {'CONFIG_ESP_PHY_MAC_BB_PD=y','CONFIG_PM_SLP_DISABLE_GPIO=y','CONFIG_BT_NIMBLE_ENABLED=y','CONFIG_BT_BLUEDROID_ENABLED=y',
           'CONFIG_BLE_MESH=y','CONFIG_FREERTOS_UNICORE=y','CONFIG_PM_DFS_INIT_AUTO=y'}
if required - cfg or blocked & cfg:
    raise RuntimeError(f'Unexpected sdkconfig: missing {required-cfg}, forbidden {blocked&cfg}')
run(scripts/'ninja.exe','-C',build,'-j8','app')
if not (build/'nivea_pm.bin').is_file() or (build/'nivea_pm.bin').stat().st_size > 0x640000:
    raise RuntimeError('Missing app or oversized H716 application')
symbols = subprocess.check_output([xt/'xtensa-esp32s3-elf-nm.exe',build/'nivea_pm.elf'], env=env)
for sym in ('vApplicationSleep','esp_pm_configure','esp_light_sleep_start','__wrap_esp_light_sleep_start'):
    if not re.search(rb' [Tt] '+sym.encode()+rb'\r?$', symbols, re.M):
        raise RuntimeError('PM link check failed: '+sym)
print('Verified automatic PM, BLE main XTAL modem sleep, wrapper and application capacity')
