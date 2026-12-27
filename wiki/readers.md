# Readers

Which readers Doorink runs on, and what a new one needs.

| Reader | Tested | Light | Side switch | Build |
| --- | --- | --- | --- | --- |
| **BOOX Picco** | yes | yes | yes | `picco` |
| Seeed reTerminal E1001 | builds only | no | no | `e1001` |
| Seeed reTerminal Sticky | builds only | no | no | `sticky` |
| Waveshare ESP32-S3-ePaper-3.97 | builds only | no | no | `ws397` |
| Xteink X4 Classic | builds only | no | no | `x4c` |
| Xteink X4 Pro | builds only | yes | no | `x4pro` |

The pictures in this wiki are drawings of a BOOX Picco.

## What "builds only" means

Nobody has run Doorink on it yet. Buttons, power, sleep and which way up the picture is are all unknown, so there is no file to install, and `pio run -t upload` refuses.

If you try one, make a full backup first and know how to restore it. If the picture is upside down, add `-DDOORINK_UPSIDE_DOWN=1`. [Reports are welcome](https://github.com/hersh-gupta/doorink/issues).

## Add another reader

It needs:

- a screen of 800 by 480,
- an ESP32-S3 with extra memory,
- the support of the [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk), and
- buttons for power, up and down.

See [Build it yourself](build.md).
