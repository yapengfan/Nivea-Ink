# License status

## Project-wide license

The repository currently has **no root-level LICENSE file and no project-wide license declaration**. A public Git repository is not, by itself, an open-source license.

Until the project owner declares a license:

- Do not claim that Nivea Ink is open source.
- Do not assume permission to redistribute modified firmware or Bridge builds beyond rights granted by the third-party components.
- The V0.40 release assets are prepared as a **draft**; they are not a public open-source release.

## `firmware/LICENSE`

`firmware/LICENSE` contains the **GNU General Public License version 3**. Its exact scope and provenance are not documented as a project-wide declaration. It appears alongside the board/driver support material and must not be read as automatically licensing the whole project.

The project owner should confirm:

1. Whether `firmware/LICENSE` covers the LILYGO driver/board files only or a broader firmware scope.
2. What project license is intended for the Nivea Ink application and Bridge.
3. Whether the chosen project license is compatible with the GPLv3 material and all third-party dependencies.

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
| GPLv3 file | `firmware/LICENSE` | GNU GPL v3; scope to be confirmed |
| Bleak | Bridge Python dependency | MIT |
| truststore | Bridge Python dependency | MIT |
| WinRT Python packages | Windows media/location dependencies | MIT |
| jsonschema | Bridge Python dependency | MIT |
| icalendar | Bridge Python dependency | BSD-2-Clause |
| python-dateutil | transitive dependency | BSD-3-Clause |
| tzdata | transitive dependency | Apache-2.0 |
| NimBLE-Arduino / other PlatformIO dependencies | firmware build dependencies | See upstream package license; not restated here |

Additional transitive Python packages and PlatformIO libraries may carry their own licenses. Review the installed package metadata and upstream repositories before distributing a binary.

## Release status

- Nivea Ink is currently not prepared for a public binary release and has no unified project license.
- The V0.40 firmware/bridge assets are retained as an internal **Draft Release** for maintainers; they are not a public download and are not an open-source release.
- The historical V0.39 GitHub release does not establish a project-wide license for the current code.
- Do not add a root MIT/Apache license or remove the existing `firmware/LICENSE`/third-party licenses without a deliberate owner decision.

## Owner decision (not blocking repository browsing)

A future owner decision may choose:

- a project license compatible with the GPLv3/third-party material;
- a documented dual-license/compatibility approach;
- a deliberate “all rights reserved / no public binary release” posture.

This decision is not required for using the public repository as documentation and source-learning material. Until it is made, do not claim the project is open source or publish the Draft Release as a formal release.
