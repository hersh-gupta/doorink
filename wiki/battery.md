# Battery

What uses the battery, and how to make a charge last.

## Take the microSD card out

Doorink does not use the card, but the card drains the battery as long as it is in. On the one reader measured, going from 92% to 85% took:

| | Time |
| --- | --- |
| With the card | about 3 hours |
| Without it | about 17 hours |

With the card, a charge lasted about 2 days. Without it, that pace comes to about 10 days, estimated from one 20-hour run.

> [!NOTE]
> That was measured before departures came from Transitous. Updates now download more and take longer, so expect less. It has not been measured again yet.

## When it updates

The reader naps between minutes, and Wi-Fi is on only during an update or while the phone page is open. At first it updates:

| | How often |
| --- | --- |
| Departures | every 10 minutes |
| Departures, weekdays 7 to 10 AM | every 3 minutes |
| Weather | every 30 minutes, and every 2 hours at night |
| Calendars | every 2 hours |

Longer times on the [phone page](phone-page.md#update-times) save battery.

An update that fails is tried again after 1, 2, 4, 8 and then every 16 minutes, or at the usual time if that is sooner.

## See how it is doing

Hold the power button for the status page. It says how full the battery is and how long the reader has been unplugged.

For more, plug it in, open the USB serial port and send `?`. It lists the last 300 updates, which are forgotten when it restarts, and the last 8 restarts.
