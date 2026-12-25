# Doorink

An entryway dashboard for small e-ink readers: time, weather, transit departures and alerts, and your calendars.

![The main, trouble, calendar, night, status and phone page screens](docs/screens.png)

It runs on the **BOOX Picco** only, and knows **Boston** only: departures and alerts are the MBTA's, and the time zone
and the place for the weather are fixed in the code. This is an unofficial project, not made or supported by BOOX.
Flashing other firmware is at your own risk.

It replaces the reader: there are no books, audio or Bluetooth. It uses the
[FreeInk SDK](https://github.com/crossfade-reader/freeink-sdk), and its board settings come from
[CrossFade](https://github.com/crossfade-reader/crossfade-reader).

Not in this version yet: touch.

## What it does

- **Main screen:** minutes to the next train or bus you can still reach on foot, for two stops. Also the weather now
  and for the next three days, and the time. The words beside the time are an MBTA alert, or else the next event
  today or tomorrow, or else the date.
- **Trouble screen:** takes over when one of the two lines is suspended, replaced by shuttles or 25 minutes late
  or more. It shows the other line and a third stop as a stand-in.
- **Night, 10 PM to 6 AM at first:** a black screen with a large clock, tomorrow's weather, tomorrow's first event and
  a 5% amber light.
- **Calendar page:** the next six events from every calendar, up to two weeks ahead. Press Up to see it for a minute.
- **Battery:** a small mark with the percentage on every screen, with a bolt while plugged in.
- **"sched"** instead of "min" means the time is from the timetable, because no live time was available.
- **A dash** means there is no departure to show, or the data is more than 25 minutes old.

| Button | Does |
| --- | --- |
| Power, short press | Updates now. At night it also shows the main screen for a minute. |
| Power, held | Status page: battery, how long it has been unplugged, Wi-Fi, last update |
| Up | Calendar page |
| Down | Front light on for a minute. Press again to end it sooner. |
| Up, on the status page | Phone page |
| Down, on the status page | Change the Wi-Fi |

The first start shows a QR code for joining the Picco's own temporary network, where you pick your home Wi-Fi. The
password is stored on the Picco, unencrypted, and is not in this folder.

## The phone page

Hold the power button for the status page, then press Up. The Picco joins the home Wi-Fi and shows a QR code. The page
changes the stops, walking times, calendars, alerts, update times, night hours and light.
The phone must be on the same Wi-Fi.

![The phone page: stops, choosing a stop, alerts, and the light](docs/phone-page.png)

**It is never left running.** It closes when you save, when you press the power button, after five minutes without use,
after half an hour in all, or after five wrong codes. Then Wi-Fi goes off again.

- The code is new each time. The QR code carries it, so it only needs typing when the address is typed.
- Stop names come from the MBTA, looked up by the phone itself. The first two stops are always on the screen and the
  third is the stand-in on the trouble screen.
- A calendar link (`https://` or `webcal://`, up to four) is tried by the Picco before it is added. **Anyone who has
  such a link can read that calendar.** Saved links are never sent back to the page or written to the log, and are not
  in this folder or the firmware file. They are stored on the Picco unencrypted, so a backup of its flash contains them.
- The page is plain `http`, so what you type is protected only by the home Wi-Fi's own encryption.
- Alerts can be turned off for each stop. That also stops the trouble screen from appearing for it.
- Planned work and broken elevators can last for days, so they take turns with the next event, a minute each.

The page is `web/phone.html`, and the rules for what it may save are in `lib/dash/settings.cpp`. To try it without a
Picco, run `sh tools/test.sh` and then `python tools/page_server.py`.

The calendar reader in `lib/Calendar` is CrossFade's, unchanged.

## Power

It naps between minutes. Wi-Fi is on only during an update or while the phone page is open. Unless changed on the phone
page, it updates every 10 minutes by day, every 3 on weekdays from 7 to 10 AM, and every 2 hours at night for the
weather. Calendars are checked every 2 hours along with those, and downloaded again only if they changed or a new day
began. While plugged in it does not nap, so a computer can reach it.
Battery life has not been measured yet. The status page and the USB serial output keep a record of each run.

## Change it

The stops and times it starts out with are in `lib/dash/settings.cpp`. The place for the weather is in
`lib/dash/config.h`.

    pio run                 (from PowerShell; Git Bash is not supported by the ESP32 tools)
    sh tools/test.sh        (from Git Bash) tests on this computer, and pictures of every screen in build/
    sh tools/live.sh        (from Git Bash) the same requests the Picco makes, with today's answers, in build/live.png
                            (add a file of "label link" lines to include calendars)

## Flashing

Only the app is written, at `0xE0000`. The BOOX bootloader, partition table and recovery stay as they are. **Never write
to 0x0 and never erase the flash.** Keep a full backup first.

    uvx esptool --chip esp32s3 --port COM3 write-flash 0xE0000 .pio/build/picco/firmware.bin

The build also leaves `firmware.factory.bin`, `bootloader.bin` and `partitions.bin` in that folder. Do not flash them:
they would replace the BOOX parts that make recovery possible.

If the computer cannot see the Picco, it is napping: press the power button, which keeps it awake for 20 seconds.

## Licences

Archivo is under the SIL Open Font License (`assets/OFL.txt`). The FreeInk SDK, and the build scripts and calendar
reader taken from CrossFade, are under the MIT licence (`licenses/`).
