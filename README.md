# Doorink

![Doorink: your personal dashboard on a small e-ink reader by the door](docs/shot-link.jpg)

An entryway dashboard for small e-ink readers. It shows the minutes to your next train or bus, the weather, alerts, and
your calendars if you want them. You set it up from your phone, and it runs for days on a charge.

**[Read the wiki](https://hersh-gupta.github.io/doorink/)**, or go straight to a page:

| | |
| --- | --- |
| **Start** | [Install](wiki/install.md) · [Set it up](wiki/setup.md) · [Update or go back](wiki/update.md) |
| **Use it** | [Screens](wiki/screens.md) · [Buttons](wiki/buttons.md) · [Phone page](wiki/phone-page.md) · [Calendars](wiki/calendars.md) · [Battery](wiki/battery.md) · [Troubleshooting](wiki/troubleshooting.md) |
| **Where it works** | [Weather](wiki/weather.md) · [Transit](wiki/transit.md) · [Readers](wiki/readers.md) |
| **Behind it** | [Privacy](wiki/privacy.md) · [Build it yourself](wiki/build.md) · [Credits](wiki/credits.md) |

## Before you start

- **This is an alpha.** It is unofficial, not made or supported by the maker of any reader. Flashing other firmware is at
  your own risk, so make a full backup first.
- **Readers:** it has been developed and tested on the BOOX Picco, and [builds for five more](wiki/readers.md).
- **Your city:** departures work wherever [Transitous](https://transitous.org/sources/) has your transit agency. They are
  live when the agency publishes live times, and [from the timetable](wiki/transit.md) otherwise.
- **It replaces the reading software.** There are no books, audio or Bluetooth while it is installed.

![Example screens for Boston, Seattle, Berlin and Paris](docs/shot-cities.jpg)

## Build it

    git clone https://github.com/hersh-gupta/doorink
    cd doorink
    git submodule update --init
    pio run                 (from PowerShell on Windows)
    sh tools/test.sh        (from Git Bash) tests on this computer, and pictures of every screen in build/

[Build it yourself](wiki/build.md) has the rest, with how to flash it. **Never write to 0x0 and never erase the flash.**

## Credits

Doorink uses the [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk), and its board settings and calendar reader come
from [CrossFade](https://github.com/crossfade-reader/crossfade-reader). Transit data is from
[Transitous and the agencies it gathers](https://transitous.org/sources/) and ©
[OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, and the weather from
[Open-Meteo](https://open-meteo.com/).

Doorink is under the MIT license, in `LICENSE`. The licenses of its parts are in [`licenses/`](licenses/README.md).
