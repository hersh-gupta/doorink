# Update or go back

Install a newer version, or put your reader back the way it was.

## Update to a newer version

On a Picco:

1. Put the new `doorink-picco.bin` in the kit's folder in place of the old one.
2. With the side switch on, do [the install step](install.md#3-install) again.
3. Hold power for the status page, which shows the version you now have.

Your Wi-Fi, stops and calendars stay.

You can also do it [from your browser](install.md#or-install-from-your-browser). Skip the Recovery screen, which Doorink doesn't have: plug the reader in with its side switch on, and start at step 2.

> [!NOTE]
> Each update with the kit makes another backup. Those include your calendar links, and anyone with such a link can read that calendar.

## Go back to what you had

On a Picco, plug it in with its side switch on. Use the first backup you made, the one from before Doorink. In the kit's folder, run this with your file's name.

**Windows:**

```
.\fix-picco-windows.bat --restore backups\YOUR-BACKUP.bin
```

**Mac or Linux:**

```
bash fix-picco-mac-linux.command --restore backups/YOUR-BACKUP.bin
```

It asks first, then takes about 3 minutes. This brings back the software, settings and Wi-Fi from that day, and removes Doorink and its settings.

## If you no longer have the backup

Download BOOX's software from [its firmware page](https://www.booxtiles.com/firmware) and install that file with the kit, the way you installed Doorink. This brings back the reading software, but not your old settings.

The page can also install it for you, though nobody has tried that from Doorink yet. In Chrome or Edge, plug the reader in with its side switch on, choose **OTA update**, pick the newest version in the list, and click **Connect and update app**.
