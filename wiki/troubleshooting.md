# Troubleshooting

When something is missing, wrong or stuck.

## A dash in place of the minutes

There is no departure to show, or the last update is more than 25 minutes old. Press power to update.

## Not updating

![Dashes on the main screen, and the words Not updating](../docs/img/reader-lost.webp)

The reader could not get anything new since the time it shows. Check that your Wi-Fi works, then press power. If you changed your Wi-Fi's name or password, hold power for the status page and press Down.

## "sched" beside a time

That trip has no live time, so this one is from the timetable. Some agencies publish [only the timetable](transit.md). A few of these trips never run.

## My stop or line is not found

- Check the place at the top of the phone page. Stops near it are found first.
- Try fewer words, or the name as it is on the sign.
- A line is listed only when it leaves in the coming hours.
- Your agency may be missing from [Transitous](https://transitous.org/sources/).

## A departure I can see coming is not on the screen

It leaves sooner than your walk takes. Lower **Minutes to walk there** on the [phone page](phone-page.md#stops), or set it to 0.

## The Wi-Fi does not connect

Check the password, and that the network is 2.4 GHz. To try again, hold power for the status page and press Down.

## The phone page does not open

Your phone must be on the same Wi-Fi as the reader. Guest networks often keep devices apart. The page closes after five minutes without use, so open it again from the status page.

## The computer can't see the reader

Check that the side switch is on, then press the power button, which keeps it awake for 20 seconds. Try another cable.

## The install stops partway

Your backup is safe, and the kit prints the command that puts it back.

> [!WARNING]
> **On a Picco, install only through the kit, and only `doorink-picco.bin`.** Never erase the flash, and never write a "factory" or "merged" file. Those can remove the parts of BOOX's software that make recovery possible.

## Something else

[Open an issue](https://github.com/hersh-gupta/doorink/issues), and say which version you have. It is at the top of the [status page](screens.md#status-page). Do not attach a backup to it.
