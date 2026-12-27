# Working on Doorink

Doorink is dashboard firmware for small e-ink readers with an ESP32-S3. It is developed and tested on the BOOX Picco. For people, the same project is explained in `README.md` and `wiki/`; start with `wiki/build.md`.

## Never do these

A mistake here can leave someone's reader unable to start, with no way back.

- Never erase the flash, and never write to `0x0`. On the Picco, only the app is written, at `0xE0000`.
- Never flash `firmware.factory.bin`, `bootloader.bin` or `partitions.bin`. The build makes them, but they would replace the maker's own.
- Never flash a connected reader without asking its owner first, each time. Make sure a full backup exists.
- Never remove `scripts/no_upload.py` or `scripts/app_only_upload.py` from a reader's build. They stop unsafe uploads.
- Never commit backups, Wi-Fi passwords, calendar links, or someone's real stops and address. Backups contain all of these, and anyone with a calendar link can read that calendar. Examples and test data are made up.

## Commands

Get the SDK first: `git submodule update --init`. You need PlatformIO and uv. On Windows, run `pio` from PowerShell and the scripts from Git Bash.

| Command | Does |
| --- | --- |
| `pio run -e picco` | Builds the firmware, and fetches the libraries that the tests need |
| `sh tools/test.sh` | Runs the tests, and draws every screen as `build/*.png` |
| `uv run --no-project --with pillow --with numpy python tools/gen_shots.py` | Makes the wiki's pictures again from those screens |
| `uv run --no-project --with markdown --with pillow --with fonttools --with brotli python tools/gen_docs.py` | Makes the site in `docs/` from `wiki/`, and fails on broken links |

After changing code, run them in this order: the build can raise the version, and the wiki shows it. The pictures are only needed after a screen changed. If the compiler trips over its own cache on Windows, run the tests again.

GitHub runs the build, the tests and the wiki check on every pull request. Passing them does not show that a change works on a reader, so say what was tried on a real one and what was not.

## Where things are

- `lib/dash/`: the dashboard itself. It has no Arduino code, so the tests run it on a computer. Keep it that way.
- `src/`: what needs the reader, such as Wi-Fi, buttons, sleep and the phone page's server.
- `web/phone.html`: the phone page, built into the firmware.
- `test/host/`: the tests. `test/fixtures/` holds the answers they use, so they need no network.
- `lib/Calendar/`: from CrossFade, unchanged. `freeink-sdk/` is a submodule. Edit neither here.

Made by scripts, so change the source and run the script instead:

| File | Made by |
| --- | --- |
| `docs/` | `tools/gen_docs.py`, from `wiki/` |
| `lib/dash/assets.cpp` | `tools/gen_assets.py` |
| `lib/dash/picture.cpp` | `tools/gen_picture.py`, from `assets/off.svg` |
| `lib/dash/zones.cpp` | `tools/gen_zones.py` |
| `lib/dash/version.h` | the build, which raises the last number when the code changed. Commit it with the change. |

## Things to keep

- **Readable from across the room.** Size comes before looks. Look at the drawn screens in `build/` after changing one.
- **Battery.** The reader sleeps between updates. Do not add wake-ups, requests or screen refreshes without a reason.
- **Settings survive updates.** They are stored under the name `piccodash`, from before the project was called Doorink. Renaming it would lose everybody's settings.
- **Any city, any reader.** Transit comes from Transitous, run by volunteers: keep requests few, and keep the name and address in `kTransitAgent`. `DOORINK_MBTA` is an extra for Boston and stays off in releases.
- **Untested means untested.** Only the Picco has been tried. Do not say that another reader works until someone has run it.
- **Plain words.** The wiki and the screens are written for people who do not program. Short sentences, no jargon.

## Merging and releasing

The owner decides both. Changes to `docs/` on `main` go live on [the wiki](https://doorink.netlify.app/) within seconds. A release holds only `.pio/build/picco/firmware.bin`, renamed `doorink-picco.bin`, with its SHA-256 in the notes.
