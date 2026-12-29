# DMX from a lighting desk

A lighting desk, or lighting software on a computer, can drive the sticks as fixtures over Wi-Fi,
with Art-Net or sACN.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Where this stands

DMX has been in the firmware since 0.9.14, and is in the current version, 0.9.50.

- Art-Net and sACN have been received by three sticks, on a router and with no router, from a test
  script that sends what a desk sends. The results are [below](#test-results).
- No real lighting desk has been tried yet.

<p align="center"><img src="images/dmx/universe.svg" alt="A lighting desk sends universe 1, 512 channels, by Art-Net or sACN. Each stick takes 16 channels: stick 1 from 1, stick 2 from 17, stick 3 from 33. Standard mode uses 11 of them." width="100%"></p>

## What a stick is to a desk

Each stick is one fixture with its own start address. It plays one of its own effects with the
desk's colour, brightness, strobe and speed. The desk does not send pixels: the stick draws them,
and all the sticks keep in step on their shared clock.

There are two modes. The full channel list, with every effect number, is in
[`fixtures/channels.md`](../fixtures/channels.md).

| Channels | Standard, 11 channels | Extended, 13 channels |
| --- | --- | --- |
| 1–2 | Dimmer, 16-bit | Dimmer, 16-bit |
| 3–8 | Red, green, blue, 16-bit each | Red, green, blue, 16-bit each |
| 9 | Strobe | Strobe |
| 10 | Effect, by number. 0 is plain colour | Effect |
| 11 | Effect speed. 128 is normal | Effect speed |
| 12 | | Palette: the desk's colour, a party colour, or the party colours in turn |
| 13 | | Clock: in step with the other sticks, or the stick's own time |

Fixture files for desks are in [`fixtures/`](../fixtures/): GDTF (grandMA3, and grandMA2 through
MA's converter), Open Fixture Library and QLC+.

## Universes and addresses

- Universes are counted from 1. Art-Net counts from 0, so Art-Net universe 0 (net 0, sub-net 0,
  universe 0) is universe 1 here. QLC+ counts the same way as the sticks.
- Every stick listens to universe 1 unless you change it.
- By default stick n starts at channel (n − 1) × 16 + 1. Either mode fits in those 16 channels.

| Stick | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| First channel | 1 | 17 | 33 | 49 | 65 | 81 | 97 | 113 |

Sticks 1 to 32 fit in one universe. Stick 33 starts again at 1.

The default follows the stick's number, so renumbering a stick moves it. Set a first channel by hand
in the app to keep it fixed; "Back to …" returns it to the default.

## Setting it up

<p align="center"><img src="images/app/lighting-desk.jpg" alt="A stick's page in the app: Lighting desk, with Desk mode set to Auto, Standard mode, universe 1, first channel 33" width="250"></p>

1. Put the desk, or the computer running the lighting software, on the same Wi-Fi as the sticks.
   With no router, that is the sticks' own Wi-Fi: the desk joins it like a phone (see
   [No router](no-router.md)).
2. In the app, open each stick. Under Lighting desk, set Desk mode to Auto or Desk, and check the
   mode, universe and first channel.
3. On the desk, add the sticks as fixtures (Sticks! / Stick, Standard v1 or Extended v1) at those
   addresses, and send the universe by Art-Net or sACN to the sticks.

There is a step-by-step for eight sticks in QLC+ in [`fixtures/README.md`](../fixtures/README.md).

### Desk mode

| Setting | What the stick does |
| --- | --- |
| Off | Ignores desks. The default |
| Auto | The desk takes over while it sends. When it stops, the stick goes back to the app's look: 3 s after the last sACN packet, 10 s after the last Art-Net packet, or at once when sACN says the stream has ended |
| Desk | The stick belongs to the desk. It is dark until the first packet. If the signal goes, it holds the last look, with the strobe stopped, until the desk sends again |

A stick leaves Desk only when the app sets it to Off or Auto. While a stick is in Desk, the app's
looks, cues and live frames do not show on it. Identify, the line-up colours, counting the LEDs,
the Boot button and firmware updates still do.

### Art-Net or sACN

| | Art-Net | sACN (E1.31) |
| --- | --- | --- |
| Port | UDP 6454 | UDP 5568 |
| Send to | Each stick's own address, or broadcast | Each stick's own address, or multicast to the universe's group, `239.255.0.1` for universe 1 |
| Signal lost after | 10 s | 3 s |
| More than one desk | The newest packet wins | The higher priority wins until it has been quiet for 3 s |

- Sending to each stick's own address is steadiest on Wi-Fi. Multicast and broadcast reach every
  device on the Wi-Fi, and multicast floods it when no router answers IGMP.
- A stick that is not Off answers ArtPoll, so desks that list Art-Net nodes show it by name, mode,
  address and state.
- On a computer with a VPN or more than one network, check that the lighting software sends on the
  Wi-Fi the sticks are on. In our test, a Mac sent sACN multicast to its VPN until it was told to
  use the Wi-Fi.
- Not supported: RDM, sACN synchronisation, and pixel-by-pixel control.

## Groups

DMX is set per stick, not per group. Each stick keeps its own desk mode, universe and first
channel, and stick numbers are unique across all groups, so the default addresses never clash. A
desk can drive sticks of different groups at the same time.

## Test results

On three short sticks, called A, B and C here, with a test build that came before 0.9.14, from a
test script on a Mac sending what a desk sends. 30 packets a second, for 30 s, unless said.

| Date | Network | Sent as | Stick A | Stick B | Stick C |
| --- | --- | --- | --- | --- | --- |
| 2026-12-01 | Router, 10 s | Art-Net, to each stick | 300 of 300 | 300 of 300 | 300 of 300 |
| 2026-12-01 | No router, stick A hosting | Art-Net, broadcast | 896 of 900 | 899 of 900 | 893 of 900 |
| 2026-12-01 | No router, stick A hosting | Art-Net, to each stick | 898 of 900 | 900 of 900 | 900 of 900 |
| 2026-12-01 | No router, stick A hosting | sACN, multicast | 898 of 900 | 891 of 900 | 889 of 900 |

No packet arrived damaged. Each stick showed the desk's look while packets came, and went back to
the app's look afterwards (Auto).

## Not tested yet

- A real lighting desk, or lighting software other than the test script.
- sACN on a router, and sACN to each stick's own address.
- More than three sticks.
- Extended mode, Desk mode holding a look through a lost signal, and more than one desk, on real
  sticks. They are tested in the stick's own decoder on a computer
  (`firmware/test/dmx/listen.sh`).
- The GDTF, Open Fixture Library and QLC+ files on real desks.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
