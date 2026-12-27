# What Doorink is made with

Doorink's own code is under the MIT license, in [`LICENSE`](../LICENSE). A built firmware file also contains:

| Part | License | Text |
| --- | --- | --- |
| [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk), its screen, power, light and button parts | MIT | [license](FreeInk-SDK-MIT.txt), [notices](FreeInk-SDK-NOTICE.txt) |
| Calendar reader from [CrossFade](https://github.com/crossfade-reader/crossfade-reader), `lib/Calendar` | MIT | [license](CrossFade-MIT.txt) |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | MIT | [license](ArduinoJson-MIT.txt) |
| [QRCode](https://github.com/ricmoo/QRCode) | MIT | [license](QRCode-MIT.txt) |
| [Archivo](https://github.com/Omnibus-Type/Archivo), as bitmaps | SIL Open Font License 1.1 | [license](../assets/OFL.txt) |
| [Arduino core for the ESP32](https://github.com/espressif/arduino-esp32) | LGPL 2.1 or later | [license](https://github.com/espressif/arduino-esp32/blob/master/LICENSE.md) |
| [ESP-IDF](https://github.com/espressif/esp-idf), with Espressif's Wi-Fi libraries | Apache 2.0, and others for its parts | [list](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/COPYRIGHT.html) |

The note at the end of CrossFade's license about GPLv3 and wolfSSL is about CrossFade's own firmware. Doorink does not
include wolfSSL.

To rebuild the file with a changed Arduino core, as the LGPL allows, use the versions named in `platformio.ini` and run
`pio run`.

The name in `docs/shot-link.jpg` and the wiki is set in [Playwrite TZ](https://github.com/TypeTogether/Playwrite), under the SIL Open Font
License 1.1 ([license](../assets/PlaywriteTZ-OFL.txt)). It is not in the firmware.

Departures, alerts and stop names come from [Transitous and the agencies it gathers](https://transitous.org/sources/) and
from [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors (ODbL), and the weather and town names from
[Open-Meteo](https://open-meteo.com/) (CC BY 4.0). With the `DOORINK_MBTA` option some come from the
[MBTA](https://www.mbta.com/developers) itself. The clock rules in `lib/dash/zones.cpp` are from the
[IANA time zone database](https://www.iana.org/time-zones), which is in the public domain.
