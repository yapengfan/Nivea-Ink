# License status

## Project license

Nivea Ink's **original code and documentation** are licensed under the **MIT License**:

- File: [LICENSE](../LICENSE)
- Copyright: 2026 Yapeng Fan
- SPDX identifier: `MIT`

MIT does **not** apply to third-party components, vendored libraries, fonts, board support, or other material that carries its own license. Those components remain under their original terms.

## GPLv3 and firmware scope

`firmware/LICENSE` contains the **GNU General Public License version 3**. It is retained and is not replaced, overridden or relicensed by the project MIT file.

The firmware source is retained in this repository, including the source corresponding to the published V0.40.1 firmware artifact. Anyone redistributing firmware or a derived binary must comply with the GPLv3 terms for the GPLv3-covered material, in addition to the MIT terms for project-original code and any other third-party terms.

If the exact boundary of `firmware/LICENSE` is later clarified, update this page and the component inventory without removing the license file. Do not claim that GPLv3-covered files are MIT-only.

## Release status

- **V0.40.1 is the current public release**, tagged at the MIT-license/public-documentation commit.
- The attached `Nivea-Ink-H716-Firmware.bin`, `Nivea-Ink-Windows-Bridge.zip` and `SHA256SUMS.txt` are the unchanged V0.40 binary artifacts; they were not rebuilt for the license release.
- The earlier public tag `nivea-ink-v0.40` remains immutable and points to the pre-license documentation commit. The current release uses the newer `nivea-ink-v0.40.1` tag so that the repository tag, MIT LICENSE and public documentation are consistent.
- V0.39 remains a historical release and does not establish the current license.

## Third-party components

The following licenses were found in the repository or package metadata. This is an inventory, not legal advice.

| Component | Location / use | License observed |
| --- | --- | --- |
| Open Sans Regular 1.10 | `firmware/nivea/assets/font-source/Open-Sans-2.ttf` | Apache License 2.0 (font's own notices; **not** the newer OFL 1.1) |
| Roboto | `firmware/nivea/assets/font-source/Roboto-Regular.ttf` | Apache License 2.0 |
| Source Han Sans | `firmware/nivea/assets/font-source/SourceHanSans*.otf`, `OFL.txt` | SIL Open Font License 1.1 |
| RapidJSON | `firmware/nivea/lib/RapidJSON` | MIT-style Tencent/Milo Yip license |
| ArduinoJson | `firmware/repro-libdeps/ArduinoJson` | MIT |
| Button2 | `firmware/repro-libdeps/Button2` | MIT |
| SensorLib | `firmware/repro-libdeps/SensorLib` | MIT |
| GPLv3 file | `firmware/LICENSE` | GNU GPL v3; see scope above |
| Bleak | Bridge Python dependency | MIT |
| truststore | Bridge Python dependency | MIT |
| WinRT Python packages | Windows media/location dependencies | MIT |
| jsonschema | Bridge Python dependency | MIT |
| icalendar | Bridge Python dependency | BSD-2-Clause |
| python-dateutil | transitive dependency | BSD-3-Clause |
| tzdata | transitive dependency | Apache-2.0 |
| NimBLE-Arduino / other PlatformIO dependencies | firmware build dependencies | See upstream package license; not restated here |

Additional transitive Python packages and PlatformIO libraries may carry their own licenses. Review installed/upstream license metadata before redistributing a binary.

## Redistribution checklist

1. Include the root MIT license and copyright notice for project-original code.
2. Include all applicable third-party notices/licenses (fonts, board libraries, Python dependencies, GPLv3 material).
3. For GPLv3-covered firmware material, provide the corresponding source and comply with GPLv3 redistribution terms.
4. Do not describe a binary containing GPLv3 or other third-party material as “MIT only”.
5. Do not remove existing license files when packaging or mirroring the project.

For source access, use the release tag and this repository. The release assets are binary packages; the repository is the authoritative source tree.
