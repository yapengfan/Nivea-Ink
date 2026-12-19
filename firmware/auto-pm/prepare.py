"""Prepare an isolated ESP-IDF 4.4.7 + CMake tool set using Python 3.11 on Windows."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import venv

IDF_COMMIT = '38eeba213aa695aabfd6d89aa9f5078dbe5a94c3'
MODULES = ('bt/controller/lib_esp32c3_family', 'esp_phy/lib', 'esp_wifi/lib',
           'bootloader/subproject/components/micro-ecc/micro-ecc', 'esptool_py/esptool',
           'json/cJSON', 'lwip/lwip', 'mbedtls/mbedtls', 'spiffs/spiffs', 'tinyusb/tinyusb',
           'protobuf-c/protobuf-c', 'unity/unity', 'libsodium/libsodium', 'mqtt/esp-mqtt',
           'nghttp/nghttp2', 'cbor/tinycbor', 'bt/host/nimble/nimble')


def check_idf(idf):
    def git(*args):
        return subprocess.check_output(['git', '-C', str(idf), *args]).decode().strip('\r\n')
    if git('rev-parse', 'HEAD') != IDF_COMMIT:
        raise RuntimeError('Require ESP-IDF v4.4.7 at ' + IDF_COMMIT)
    states = git('submodule', 'status', '--', *['components/' + m for m in MODULES]).splitlines()
    if len(states) != len(MODULES) or not all(s.startswith(' ') for s in states):
        raise RuntimeError('Required IDF submodule is missing or at a different commit')


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--sdk', type=Path, required=True, help='New dedicated short path for idf/ and py/')
    kit = ap.parse_args().sdk.resolve()
    if sys.version_info[:2] != (3, 11) or sys.platform != 'win32':
        raise SystemExit('Use Python 3.11 on Windows, for example the PlatformIO interpreter')
    kit.mkdir(parents=True, exist_ok=False)
    idf = kit/'idf'
    subprocess.run(['git', 'clone', '--single-branch', '--branch', 'v4.4.7', '--depth', '1',
                    'https://github.com/espressif/esp-idf.git', str(idf)], check=True)
    subprocess.run(['git', '-C', str(idf), 'submodule', 'update', '--init', '--depth', '1',
                    '--jobs=5', '--', *['components/' + m for m in MODULES]], check=True)
    check_idf(idf)
    venv.create(kit/'py', with_pip=True)
    subprocess.run([str(kit/'py/Scripts/python.exe'), '-m', 'pip', 'install',
                    '--disable-pip-version-check', '--no-cache-dir',
                    'cmake==3.31.6', 'ninja==1.11.1.3', 'setuptools<81', 'click<8.2',
                    '-r', str(idf/'requirements.txt')], check=True,
                   env=dict(os.environ, IDF_PATH=idf.as_posix()))
