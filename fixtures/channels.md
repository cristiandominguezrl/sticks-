# Stick: DMX channels

Written by `fixtures/build.py` from the firmware (revision 1, firmware 0.9.44). Do not edit by hand.

Put each stick in Desk mode in the Sticks! app and give it a universe and start address (by default stick n starts at (n - 1) × 16 + 1, so sticks 1 to 32 fit in universe 1; stick 33 starts again at 1). In Desk mode a stick is dark until the desk sends, and holds the last look if the signal is lost; the strobe stops. 16-bit channels send the coarse byte first.

## Standard v1, 11 channels

| Channel | Function | Values |
| --- | --- | --- |
| 1–2 | Dimmer (16-bit) | 0–65535 Off to full |
| 3–4 | Red (16-bit) | 0–65535 Red |
| 5–6 | Green (16-bit) | 0–65535 Green |
| 7–8 | Blue (16-bit) | 0–65535 Blue |
| 9 | Strobe | 0–7 Open; 8–255 1 to 10 flashes a second |
| 10 | Effect | See [Effects](#effects) |
| 11 | Effect rate | 0 Stopped; 1–128 A tenth of normal speed to normal speed; 129–255 Normal speed to two and a half times |

## Extended v1, 13 channels

| Channel | Function | Values |
| --- | --- | --- |
| 1–2 | Dimmer (16-bit) | 0–65535 Off to full |
| 3–4 | Red (16-bit) | 0–65535 Red |
| 5–6 | Green (16-bit) | 0–65535 Green |
| 7–8 | Blue (16-bit) | 0–65535 Blue |
| 9 | Strobe | 0–7 Open; 8–255 1 to 10 flashes a second |
| 10 | Effect | See [Effects](#effects) |
| 11 | Effect rate | 0 Stopped; 1–128 A tenth of normal speed to normal speed; 129–255 Normal speed to two and a half times |
| 12 | Palette | 0–15 Red, green and blue; 16–31 Pink; 32–47 Yellow; 48–63 Cyan; 64–79 Lime; 80–95 Orange; 96–111 Violet; 112–127 Auto: the party colours in turn; 128–255 Red, green and blue (kept for later) |
| 13 | Clock | 0–127 Shared: in step with the other sticks; 128–255 Own: this stick runs on its own time |

## Effects

The value is the effect's number. Numbers never change and are never reused; values with no effect yet play Solid.

| Value | Effect | Colour | Loop at rate 128 | Note |
| --- | --- | --- | --- | --- |
| 0 | Solid | red, green and blue | still | |
| 1 | Rainbow | red, green and blue | 54.53 s |  |
| 2 | Comet | red, green and blue | never repeats | sharp by design |
| 3 | Sparkle | red, green and blue | never repeats |  |
| 4 | Breathe | red, green and blue | 5 s |  |
| 5 | Color Wipe | red, green and blue | 26.67 s |  |
| 6 | Fire | red, green and blue | never repeats |  |
| 7 | Pulse | red, green and blue | never repeats | sharp by design |
| 8 | Chase | red, green and blue | 0.6 s |  |
| 9 | Wave | red, green and blue | 325 s |  |
| 10 | Scanner | red, green and blue | 5.03 s |  |
| 11 | Plasma | red, green and blue | never repeats |  |
| 12 | Confetti | red, green and blue | never repeats |  |
| 13 | Relay | red, green and blue | 2.5 s |  |
| 14 | Snake | red, green and blue | 10 s |  |
| 15 | Ping Pong | red, green and blue | 3 s |  |
| 16 | Ripple | red, green and blue | 6.67 s |  |
| 17 | Rain | red, green and blue | never repeats |  |
| 18 | Aurora | red, green and blue | never repeats |  |
| 19 | Stack | red, green and blue | 8.33 s | sharp by design |
| 20 | Stripes | red, green and blue | 2 s |  |
| 21 | Thanksgiving | its own | never repeats |  |
| 22 | Candlelight | its own | 38.03 s |  |
| 23 | Halloween | its own | never repeats |  |
| 24 | Christmas | its own | never repeats |  |
| 25 | Snowfall | its own | never repeats |  |
| 26 | Valentine | its own | never repeats |  |
| 27 | New Year | its own | never repeats | sharp by design |
| 28 | Thump | red, green and blue | follows the music | needs audio reactive on in the app |
| 29 | Meter | red, green and blue | follows the music | needs audio reactive on in the app |
| 30 | Sparks | red, green and blue | follows the music | needs audio reactive on in the app |
| 31 | Hop | red, green and blue | follows the music | needs audio reactive on in the app |
| 32 | Beat Relay | red, green and blue | follows the music | needs audio reactive on in the app |
| 33 | Beat Ripple | red, green and blue | follows the music | needs audio reactive on in the app |
| 34–255 | Solid | red, green and blue | still | no effect yet |
