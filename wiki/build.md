# Build it yourself

Change the code, try it on your computer, and flash your own version.

## Get the code

The last line fetches the FreeInk SDK, which Doorink needs.

```
git clone https://github.com/hersh-gupta/doorink
cd doorink
git submodule update --init
```

## Commands

You need [PlatformIO](https://platformio.org) and [uv](https://docs.astral.sh/uv/). On Windows, run `pio` from PowerShell and the scripts from Git Bash.

| Command | Does |
| --- | --- |
| `pio run` | Builds the firmware for the Picco. For others, add `-e` and a name from [Readers](readers.md). |
| `sh tools/test.sh` | Runs the tests on your computer, and draws every screen in `build/` |
| `sh tools/live.sh` | Makes the same requests as the reader, and draws today's screen as `build/live.png`. Add a file with saved settings to try other stops. |
| `python tools/page_server.py` | Opens the phone page without a reader. Run the tests first. |

## Where things are

| File | Has |
| --- | --- |
| `lib/dash/settings.cpp` | The first stops and times, and the rules for what may be saved |
| `lib/dash/dash.h` | The first place |
| `lib/dash/screens.cpp` | The screens |
| `lib/dash/transit.cpp` | Requests to Transitous |
| `lib/dash/zones.cpp` | Time zones, made by `tools/gen_zones.py` |
| `web/phone.html` | The phone page |
| `lib/Calendar` | The calendar reader, unchanged from CrossFade |

## Flash your own build

Where the app goes depends on the reader. These steps are for the BOOX Picco, the only one tried. Keep a full backup first.

```
uvx esptool --chip esp32s3 --port COM3 write-flash 0xE0000 .pio/build/picco/firmware.bin
```

Only the app is written, at `0xE0000`. The BOOX bootloader, partition table and recovery stay as they are.

> [!WARNING]
> **Never write to 0x0 and never erase the flash.** The build also leaves `firmware.factory.bin`, `bootloader.bin` and `partitions.bin`. Do not flash them: they would replace the BOOX parts that make recovery possible.

## Versions

Each time the firmware is built from changed code, the last number of the version goes up by one: 0.1.4, then 0.1.5. Building the same code again keeps it. The number is in `lib/dash/version.h`, the reader sends it to Transitous with its requests, and this wiki shows it on its front page. Change the first two numbers there by hand.

## Publish your own version

Requests to Transitous carry the name and address in `kTransitAgent`, in `lib/dash/config.h`. Put your own there, so its volunteers can reach the right person.

## Change this wiki

The pages are in `wiki/`, and the pictures come from the tests' example screens. After a change, make the site in `docs/` again with the commands below. Once it is on GitHub, [the wiki](https://doorink.netlify.app/) updates by itself.

```
sh tools/test.sh
uv run --no-project --with pillow --with numpy python tools/gen_shots.py
uv run --no-project --with markdown --with pillow --with fonttools --with brotli python tools/gen_docs.py
```

The first two are only needed after changing a screen. The four pictures of the phone page are screenshots, taken by hand.

## Checks

Every pull request on [GitHub](https://github.com/hersh-gupta/doorink) runs the tests, builds the firmware for the Picco, and checks that `docs/` matches `wiki/`.
