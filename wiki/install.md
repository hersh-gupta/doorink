# Install

Download, back up, then install. It takes about 15 minutes.

> [!WARNING]
> **This is an early test version.** It is unofficial, the maker of your reader does not support it, and installing it is at your own risk and may void the warranty.

Doorink replaces the reading software, so there are no books while it is installed. The backup you make in step 2 is how you [go back](update.md#go-back-to-what-you-had).

## What you need

- A reader Doorink has been tested on. So far that is the **BOOX Picco**, so these steps are for it. For others, see [Readers](readers.md).
- A Windows, Mac or Linux computer. The steps have only been tried on Windows.
- A USB cable that carries data. Some only charge.
- A phone, and 2.4 GHz Wi-Fi. The reader cannot join a 5 GHz network.

> [!WARNING]
> Each kind of reader needs its own file. Never install one that was made for another.

## 1. Download

- The [Picco recovery kit](https://github.com/hersh-gupta/boox-picco-recovery/archive/refs/heads/main.zip), which makes the backup and does the installing. Unzip it.
- `doorink-picco.bin` from the newest [Doorink release](https://github.com/hersh-gupta/doorink/releases). Put it in the kit's folder, next to `fix_picco.py`.

## 2. Back up

Plug the reader into the computer, and open a terminal in the kit's folder. This makes the backup and installs nothing.

**Windows:** right-click an empty spot in the folder, choose **Open in Terminal**, and run:

```
.\fix-picco-windows.bat
```

**Mac or Linux:** in a terminal, type `cd` and a space, drag the kit's folder into the window and press Enter. Then run:

```
bash fix-picco-mac-linux.command
```

The first time, it offers to install [uv](https://docs.astral.sh/uv/), a free tool it needs. Type `y` and press Enter. If it can't find the reader, [help it](#if-the-kit-cant-see-the-reader).

The backup takes about 2 minutes. You have it when the kit says **Saved** and the name of a file in its `backups` folder. On a reader that works normally, it then says that nothing needs fixing. If it offers to change something, press Enter to leave it for now.

> [!WARNING]
> **Keep this backup, and keep it to yourself.** It can put the reader back as it was. It also holds your Wi-Fi password and BOOX account details.

## 3. Install

In the same terminal, run the kit again, this time with Doorink.

**Windows:**

```
.\fix-picco-windows.bat --app doorink-picco.bin
```

**Mac or Linux:**

```
bash fix-picco-mac-linux.command --app doorink-picco.bin
```

It makes one more backup, then lists what it will change. On a reader that works normally, that is one line:

```
Install the reading software doorink-picco.bin
```

If it lists more, it found something else to repair and says what. Type `y` to go ahead. Anything else cancels, and nothing is changed.

When the reader restarts, go on to [Set it up](setup.md).

## Or install from your browser

BOOX's own [firmware page](https://www.booxtiles.com/firmware) can do step 3 instead of the kit, with no terminal. It needs Chrome or Edge on a computer.

> [!WARNING]
> **This way makes no backup.** Do step 2 first if you want to be able to put everything back exactly as it was. Without one, you can still [put BOOX's software back](update.md#if-you-no-longer-have-the-backup).

1. On the reader, hold **Power** and **Up** together for about 10 seconds, until the Recovery screen appears. Then plug it into the computer.
2. Open the [firmware page](https://www.booxtiles.com/firmware) and choose **OTA update**, not **Full flash**.
3. Drag `doorink-picco.bin` onto **Drag firmware here**. Don't pick a version from the list above it: those are BOOX's own.
4. Click **Connect and update app**, and pick the reader in the window that opens. If it asks a second time, pick it again.
5. When it's done, choose **Restart** on the reader if it still shows the Recovery screen. Then go on to [Set it up](setup.md).

> [!NOTE]
> The page accepts Doorink's file, but nobody has done a whole install this way yet. If you try it, [tell us how it went](https://github.com/hersh-gupta/doorink/issues).

## If the kit can't see the reader

BOOX's own software hides the reader from the computer, so this can happen in both steps:

1. Unplug the cable.
2. Turn the reader fully off by holding the power button. Sleep is not enough.
3. Plug the cable back in, and press power if it does not start by itself.

The kit catches it as it starts. If it says "Missed it", do the three steps again.
