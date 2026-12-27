# Light shows from a computer

A computer on the sticks' Wi-Fi can send each stick its whole strip, frame by frame, for example a
show worked out for a song.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Where this stands

Frames from a computer have been in the firmware since 0.9.1, and are in the current version, 0.9.44.
Sticks! Composer, the Mac app that writes and plays shows, is coming soon and is not available yet.
Until then, any program can send frames in the format below.

- Frames of up to 487 pixels have run on three sticks at 50 frames a second, on a router and with
  no router. The results are [below](#test-results).
- Frames of more than 487 pixels, sent in parts for long sticks, are tested on a computer only.

<p align="center"><img src="images/light-shows/frames.svg" alt="A computer sends each stick its own frames on UDP port 4878, up to 50 a second. Pixel 0 is the floor end." width="100%"></p>

## How it works

- The computer sends each stick its own frames, to the stick's own address, on UDP port 4878.
  Nothing is sent back.
- A frame is the colour of every pixel, pixel 0 at the floor end. Up to 487 pixels fit in one
  packet; longer frames are sent in up to 8 parts.
- While frames arrive, the stick shows them instead of its effect. The power limit still dims a
  frame that would draw too much.
- 1.5 s after the last frame, or at once when the last packet says the show has ended, the stick
  goes back to what it showed before. Nothing is saved and the app's look is not changed.
- The app shows "A show is playing" and disables the controls that change the look while any stick
  shows frames.
- A stick in Desk mode for a [lighting desk](dmx.md) does not show frames.

The packet format, the sequence numbers and the counters a stick reports are in
[interface: Live frames](interface.md#live-frames).

## With no router

It works the same way. The computer joins the sticks' own Wi-Fi like a phone (see
[No router](no-router.md)) and sends to each stick's address on it. The host stick is at
`192.168.4.1`; the others' addresses are in the app's list of sticks and in `/api/system`.

## Try it without Composer

[`firmware/tools/send_test_frames.py`](../firmware/tools/send_test_frames.py) sends a warm band climbing a stick,
over a dim blue background. Needs Python 3.

```sh
python3 firmware/tools/send_test_frames.py 192.168.4.1 --fps 50 --seconds 10
```

It sends up to 487 pixels, so it does not try the parts used for long sticks.

## Test results

On three short sticks, called A, B and C here, with a test build that came before 0.9.14, 50 frames a second to each of the three at
the same time, each frame the length of its stick (396 to 402 pixels).

| Date | Network | Length | Stick A | Stick B | Stick C |
| --- | --- | --- | --- | --- | --- |
| 2026-12-01 | Router | 10 s | 500 of 500 | 500 of 500 | 500 of 500 |
| 2026-12-01 | No router, stick A hosting | 30 s | 1500 of 1500 | 1500 of 1500 | 1500 of 1500 |

A handful of frames each run (0 to 4) were taken but not shown, because a newer one arrived before
the strip was ready. That is how the stick is meant to keep up. Ping to each stick during the
no-router run: no loss, 8 to 12 ms on average.

## Not tested yet

- Long sticks, with frames sent in parts.
- More than three sticks at once, and five with no router.
- A full show from Sticks! Composer with no router.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
