# Firmware

The program that runs on the controller board inside each stick, an Adafruit Sparkle Motion Mini (ESP32, 4 MB flash).

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <b>Firmware</b>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>

## What it does

- Drives the LED strip with effects, color, brightness and speed. Frame rate depends on the
  strip length and the effect.
- Shares the group's current [lighting settings](../docs/interface.md#scene) and keeps each
  stick's individual overrides.
- Keeps the strip under what the power supply can give by dimming a frame that would draw too much.
- With no Wi-Fi yet, opens its own network (`Setup new stick 548C`, for example) and serves the
  app there, so a
  phone can give it the router login.
- With a Wi-Fi, joins it and answers at `http://sticks.local`. With no router, one stick makes the
  Wi-Fi for the others ([No router](../docs/no-router.md)).
- Serves the [control app](../app/), which is packed into the firmware, and speaks the
  [interface](../docs/interface.md): settings, rename, number, LED count, direction, identify,
  restart, reset, forget Wi-Fi.
- Finds the other sticks, keeps in step with them and passes the Wi-Fi login to new ones.
- Belongs to a group, which has its own look, order and clock.
- Runs [games](../docs/games.md) for phones on the Wi-Fi, with no computer.
- Plays [light scores](parade/) in time with music and has [eight Live effects](parade/#the-pads).
  The phone displays all eight pads.
- Follows music with its microphone: a pulse on the beat, or a whole show made up as it listens.
- Takes orders from a lighting desk ([DMX](../docs/dmx.md)) and frames from a computer
  ([Light shows](../docs/light-shows.md)).
- Checks sticks.party for a new version when it joins or rejoins a router. Installation waits
  for a request from the app. See [Updates](../docs/updates.md).
- Remembers its name, number, strip, group and settings across restarts.

## Where this stands

The current version is [0.9.49](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.49).
It includes the control app. See the [changelog](../CHANGELOG.md) for earlier releases.

| | Part | Where it stands |
| --- | --- | --- |
| <img src="../docs/images/slip-working.svg" alt="Working" height="26"> | Effects | The [tests](#testing) compare the firmware with the app's JavaScript |
| <img src="../docs/images/slip-working.svg" alt="Working" height="26"> | Wi-Fi, shared timing and groups | Tested with multiple groups on a router and with simulated sticks |
| <img src="../docs/images/slip-working.svg" alt="Working" height="26"> | [Updates](../docs/updates.md) | Seven sticks updated to 0.9.37 from the app. Version 0.9.40 adds a fresh check after each router connection. |
| <img src="../docs/images/slip-working.svg" alt="Working" height="26"> | [Games](../docs/games.md) | The sticks run five games |
| <img src="../docs/images/slip-working.svg" alt="Working" height="26"> | [Light shows from a computer](../docs/light-shows.md) | Run on three sticks |
| <img src="../docs/images/slip-building.svg" alt="In progress" height="26"> | [Songs and pads](parade/) | Stored scores survive firmware updates. The new pad animations still need a visual check on physical strips. |
| <img src="../docs/images/slip-building.svg" alt="In progress" height="26"> | [No router](../docs/no-router.md) | Run with five sticks. Games and updates in this mode have not been tested. |
| <img src="../docs/images/slip-building.svg" alt="In progress" height="26"> | [DMX](../docs/dmx.md) | Three sticks received DMX from a test script. A physical desk has not been tested. |
| <img src="../docs/images/slip-building.svg" alt="In progress" height="26"> | [Microphone show](live/) | Runs on the sticks. How well it follows the music is still being assessed. |
| <img src="../docs/images/slip-written.svg" alt="Written" height="26"> | First flash | Build from source for a new board. There is no released file for this yet. |

## Light patterns

When a stick is not running an effect, the strip shows what it is doing. In the pictures the
bottom of the stick is on the left.

| Pattern | What you see | What it means |
| --- | --- | --- |
| <img src="../docs/images/firmware/pattern-setup.svg" alt="A soft yellow light part way up a dark strip" width="120"> | A soft yellow light walking up | Waiting to be given a Wi-Fi. Its own network, `Setup new stick` and four characters, is open |
| <img src="../docs/images/firmware/pattern-joining.svg" alt="The bottom end of the strip lit cyan, the rest dark" width="120"> | The bottom tenth breathing cyan | Looking for its Wi-Fi after start-up |
| | Two red pulses at the bottom tenth | A saved Wi-Fi could not be joined, or an update failed. After a failed join the yellow light follows |
| | Its effect, while the app does not list it | No Wi-Fi for 90 seconds: the stick plays its saved effect alone. Its setup network stays open and it keeps looking. A stick that was never given a Wi-Fi keeps the yellow light, and the yellow light returns while a phone is on its setup network |
| <img src="../docs/images/firmware/pattern-joined.svg" alt="A comet part way up a rainbow strip" width="120"> | A cyan comet climbing from bottom to top, the effect arriving behind it | Joined the Wi-Fi. (The app's "fire" and "sweep" checks send a warm white comet over the effect instead) |
| <img src="../docs/images/firmware/pattern-updating.svg" alt="A gold pearl climbing over a blue and turquoise trail" width="120"> | Rising Pearl climbs from the base to the tip, leaving a trail of deep blue and turquoise | The pearl shows how much of the update has arrived. It pauses if the transfer pauses. Keep the power connected |
| | A soft mint light sweeps from the tip to the base and fades to black | The update is installed. Keep the power connected until the stick restarts |
| <img src="../docs/images/firmware/pattern-identify.svg" alt="The whole strip lit warm white" width="120"> | The whole stick flashing warm white for three seconds | Being identified from the app |
| <img src="../docs/images/firmware/pattern-lineup.svg" alt="Cyan with a dark band near the top" width="120"> | A color with one or more dark bands | Set the order is open. Match the color and gaps to the phone. The pattern stays with the stick as it moves. |
| <img src="../docs/images/firmware/pattern-forget.svg" alt="The whole strip lit red" width="120"> | A red bar climbing, then the whole stick pulsing red | The Boot button is held. The bar starts after 1.5 seconds; letting go before the top does nothing. Whole stick red (10 seconds): let go to forget the Wi-Fi |

If the router goes away while a stick is running, the stick keeps showing its effect and tries to
rejoin every 10 seconds.

## Buttons

The board has two buttons.

| Button | Action | What happens |
| --- | --- | --- |
| Boot | Short press (under 1.5 seconds) | Next effect, on all sticks |
| Boot | Hold for 10 seconds, until the strip turns red, then let go | The stick forgets the Wi-Fi it is on and restarts. It joins another saved network in range, or opens its setup network |
| Reset | Press | The board restarts. The firmware cannot read this button |

## With no router

The sticks have a Wi-Fi of their own, named `Sticks! Party`. They make it a minute after they join
a router, and the app can make it or change it. Every stick saves it like any other
network. A stick that finds none of its saved networks in range hosts it: stick 1 first,
each higher number a few seconds later, unless it finds another stick hosting it and joins that
one. The phone joins it with the password the app shows, and the app is at `http://sticks.local`
as usual. Up to 5 sticks and 3 phones. If the host goes off, the stick with the lowest number
takes over. The whole of it is on the [No router](../docs/no-router.md) page.

## How sticks work together

<p align="center"><img src="../docs/images/firmware/heartbeats.svg" alt="Five numbered sticks on one Wi-Fi network, each sending a heartbeat twice a second. Stick 1 is the leader and answers at sticks.local." width="100%"></p>

There is no central server. Every stick sends a short "heartbeat" to the whole network twice a
second (UDP broadcast, port 4877): who it is, its settings, the scene it is showing and what time
it thinks it is. From what it hears, each stick:

- keeps a list of the others, and remembers them across restarts so the app can say one is missing.
  A stick not heard for 6 seconds counts as off. One network holds 32 sticks, every group
  counted (`MAX_STICKS`, `src/model.h`). A stick heard when 32 are already on is left out and
  named in the app; when one of the 32 has been off for 6 seconds, it takes that place;
- numbers itself: a new stick takes the lowest free number. If two sticks have the same number for
  3 seconds, one of them takes the lowest free number instead;
- agrees who leads: the lit stick with the lowest number. Switch the leader off and the next one
  takes over within a few seconds. A stick that has just started waits 4 seconds before it can lead;
- takes the newest scene, so a change made through any stick reaches all of them;
- sets its clock by the leader's. Effect time is worked out from that shared clock, so the sticks
  stay in step without sending frames to each other.

Every stick is in one group ([interface: Groups](../docs/interface.md#groups)), and its heartbeat
says which (`g`, with the group's name `gn` and the name's revision `gr`). The leader, the scene,
the line and the clock above are each group's own: a stick takes them only from sticks in its group,
and acts on a command for a whole group only when a stick of its group passed it on (commands carry
the sender's group too). It still lists every stick it hears, numbers stay unique across groups,
and one stick on the whole network, the lit one with the lowest number in any group, answers to
`sticks.local`; the others answer to `sticks-xxxx.local`, where `xxxx` is the end of the stick's id.
Each stick also announces a `_sticks._tcp` mDNS record with its id, group and firmware
([interface: Finding sticks](../docs/interface.md#finding-sticks)).

A command for another stick (rename, number, identify, its own color, restart) is passed on by the
stick the phone is talking to. It is sent three times a few milliseconds apart, because Wi-Fi
sometimes drops a broadcast.

## Giving a new stick the Wi-Fi login

<p align="center"><img src="../docs/images/firmware/wifi-login.svg" alt="Three steps: a new stick calls out by radio, the app lists it and you tap Add, then sticks on the Wi-Fi send it the network name and password and it joins." width="100%"></p>

Only the first stick is set up by hand. Join its `Setup new stick` network with a phone, and the
app opens so you can pick the router's network and type its password. After that:

1. A new stick calls out "I am new" by [ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html),
   a short radio message that needs no network. It does not know the router's channel, so it steps
   through channels 1 to 13, a moment on each. A full round takes about 11 seconds. It pauses
   while a phone is connected to its setup network.
2. Sticks already on the Wi-Fi hear it and the app lists it under "new sticks nearby".
3. When you tap Add, those sticks answer the new stick's next call with the network name and
   password. It saves them and restarts onto the Wi-Fi, where it numbers itself.

The login is sent unencrypted, and only during the minute after Add is tapped. Someone within
radio range running changed firmware during that minute could receive it.

## Saved networks

A stick keeps up to six networks with their passwords. When it starts it scans and joins the one
it used last if that is in range, otherwise the strongest saved one. If none is in range, or none
lets it in, it opens its setup network and looks again every 30 seconds while no phone is
connected to it, so it joins by itself when a saved network appears.

In the app, Sticks → Network lists the saved networks. "Add or change Wi-Fi" saves a network on every
stick, by picking one in range or typing a name for a place the sticks are not at yet, and can move
all the sticks to it. A running stick cannot test a password first: if it is wrong, each stick goes
back to a saved network that is in range. Forgetting a network removes it from every stick that is
on at the time.

For five minutes after the owner gives a stick a network, that stick hands the login by radio to
any stick it has met before that calls out as new, without a tap in the app. A password is never
sent back to a phone.

## To the beat

The leading stick listens with the board's microphone. When the sound jumps well above its level
over the last second, that is a beat: the stick tells the others and every strip swells and falls
away together. Beats closer than a third of a second apart are ignored, so the whole strip never
pulses faster than three times a second.

The microphone is switched on the first time it is needed, not at start-up. If switching
it on ever crashes the board, the next start leaves it off, so the lights still run.

**To the beat** on the Effects tab makes any effect move this way. The family Follows the music has
seven effects made for it, and Auto DJ, the [microphone show](live/), which chooses what to play as
it listens. Its 21 show effects are also available individually. The Live tab is for playing pads
and songs
from the phone.

## Games, songs and updates

Each has its own page:

| Part | Page | In short |
| --- | --- | --- |
| Games | [`docs/games.md`](../docs/games.md) | The stick that answers at `sticks.local` runs the game and tells each stick what to draw, fifty times a second |
| Songs and pads | [`parade/`](parade/) | A song is a list of timed light cues. Songs are stored on the stick, in a part of its memory an update does not touch |
| Updates | [`docs/updates.md`](../docs/updates.md) | A stick looks at sticks.party, downloads a new version when the app asks, checks its signature, and goes back to the old one if the new one does not start |

## Putting a released version on a board

A stick that already runs Sticks! is updated from the app: see [Updates](../docs/updates.md).

A new board needs a first flash over USB, with firmware you build yourself. There is no released file
for this yet. See [Building it yourself](#building-it-yourself): `pio run -t upload` writes
everything a new board needs.

If the board ran something else before, run `pio run -t erase` first. It clears the old program's
settings. The stick then opens its setup network, `Setup new stick` and four characters.

## Building it yourself

Use [PlatformIO](https://platformio.org/) and Node 22 with npm. Run these commands from
this folder. Install the pinned JavaScript bundler on a new checkout and whenever
`app/package-lock.json` changes.

```sh
npm ci --prefix ../app --ignore-scripts
pio run
```

Flash a board over USB:

```sh
pio run -t upload
```

Read the board's log (115200 baud):

```sh
pio device monitor
```

The build packs [`../app/web`](../app/web) into `src/web_assets.h` first
([`tools/embed_web.py`](tools/embed_web.py)). The firmware is about 1.5 MB including the app. Each
of the two firmware slots holds 1.9 MB. The built file for app updates is
`.pio/build/mini/firmware.bin`.

A build made this way is your own: it is not signed with the Sticks! release key. A stick running
it takes any update file from the app, and is still offered released versions from sticks.party.
GitHub Actions builds the published firmware without Wi-Fi credentials or personal song scores.
See [Publishing a version](../docs/updates.md#publishing-a-version).

To flash several sticks in a row without typing the Wi-Fi login into each, put it in the shell
first. It is built into the firmware and used by a stick that has no Wi-Fi saved; it is not written
to the repository. Do not give such a build to anyone else: it holds your Wi-Fi password.

```sh
export STICKS_WIFI_SSID="the network"
```

```sh
export STICKS_WIFI_PASS="its password"
```

```sh
pio run -t upload
```

Build settings, in [`platformio.ini`](platformio.ini):

| Setting | Value |
| --- | --- |
| LED data pin | 32 |
| Boot button pin | 0 |
| Microphone pins | 23 (clock), 10 (word select), 9 (data) |
| LEDs per stick | 600 until it is set in the app, up to 1200. A 5 ft stick with two reels has about 600 |
| Current limit | 2600 mA up to 600 LEDs, 3000 mA above (`src/model.h`) |
| Strip direction | Pixel 0 at the bottom. Can be changed per stick in the app |

## Testing

The tests run on a computer. No board is needed. Run them from this folder, for example:

```sh
test/effects/run.sh
```

```sh
test/mesh/run.sh
```

Most tests have a `run.sh` in [`test/`](test/). See the
[checks workflow](../.github/workflows/checks.yml) for the tests that run on GitHub.

| Test | What it checks | Needs |
| --- | --- | --- |
| `effects` | Runs the effects in C++ and in the app's JavaScript over about a million values (times, stick numbers, positions, colors, strip lengths) and compares every channel | Node and a C++ compiler |
| `dmx` | Reads Art-Net and sACN packets as QLC+ sends them, start addresses and universes, sACN priority and stream end, Off, Auto and Desk mode (timeouts, hold, dark until the first packet), both fixture modes with their 16-bit channels, the effect numbers against the firmware's effects, the rate curve, the strobe, the effect time and the ArtPollReply | A C++ compiler |
| `loops` | Draws every effect for ten minutes of effect time and fails if an effect on the desk jumps; Pulse, Stack and New Year are sharp by design. Writes `fixtures/effects.json` with `--json` | A C++ compiler |
| `livingday` | Living Day as the firmware draws it today (current limit, gamma, a long stick's blur and rounding), on the 1,008-LED, 900-LED and party sticks: never at the current limit at 100 %, the same light per LED on all three, the four scenes about alike, the evening dimming, and dim gold left out rather than shown as dim red. `survey.cpp` and `preview.py` there print figures and make simulated before/after pictures | A C++ compiler |
| `mesh` | Starts six sticks on a pretend network (delays up to 25 ms, 5 % of packets lost, every stick's clock starting somewhere else). Checks that they number themselves, agree on a leader, show the same scene at the same effect time, pass commands on exactly once, and carry on without a jump when the leader is switched off and when it comes back. Then splits them into two groups and checks each keeps its own scene, leader and clock through 30 minutes of changes in the other, that one stick on the network answers `sticks.local`, and that a group keeps its id, name and look when its leader is switched off | A C++ compiler and ArduinoJson, which PlatformIO downloads on the first `pio run` |
| `songstore` | Stores the test songs the way a stick keeps them and checks they read back as the same songs, cues and beats, and that a damaged file is refused | A C++ compiler and Python 3 |
| `fwsig` | The check a stick makes on a release's signature: a real signed build passes, changed ones are refused | A C++ compiler |
| `frames` | The live-frame packet from a computer and when a stick shows a frame | A C++ compiler |
| `compose`, `fastpath` | A short stick's picture is unchanged by the code that blurs motion on a long stick, and the faster maths a long stick uses stays within its bounds | A C++ compiler |
| `showfx` | The app's show effects draw exactly what the firmware's do, over every effect and flag | Node and a C++ compiler |
| `live` | The show made from the microphone: the listening and the rules that pick what to show | A C++ compiler and ArduinoJson |
| `parade` | Song rendering, cue timing and pad effects. The full suite needs external song data. | A C++ compiler and Python 3 |
| `node test/parade/pads.mjs` | Compares the Live pad animations in the browser and firmware without any songs | Node and a C++ compiler |
| `level` | Where a stick's lights are (the usual sizes of the two builds, a stick's own sizes) and the level lines: sticks of different builds show them at the same heights, and nothing is drawn past the strip | A C++ compiler |
| `recall` | Scene settings and individual overrides for groups of 1–32 sticks, including stale and invalid commands | A C++ compiler and ArduinoJson |
| `update` | Router connection and retry timing, update light patterns and strip output | A C++ compiler |
| `games` | The games' rules, tick by tick, against a reference version of each game, and the room with pretend phones. Needs the reference games, which are not in this repository yet | Node, a C++ compiler and ArduinoJson |
| `score2` | A second kind of song, drawn from a fuller description of the music. Needs song data that is not in this repository | Node, Python 3 and a C++ compiler |

## Source files

| File | Contents |
| --- | --- |
| [`src/main.cpp`](src/main.cpp) | Start-up, the main loop and the button |
| [`src/model.h`](src/model.h) | The plain data: scene, stick |
| `src/mesh.*` | Finding the other sticks, the leader, the shared clock, groups. No hardware in it |
| `src/wallclock.*` | The time of day for Living Day: internet time, and the time zone and wake and bed times from the `clock` command |
| `src/state.*` | What the stick knows, kept in flash |
| `src/lights.*` | The strip: effects, status patterns, current limit |
| [`src/effects.h`](src/effects.h) | Effect definitions shared with [`app/web/js/effects.js`](../app/web/js/effects.js) |
| [`src/fx2.h`](src/fx2.h), [`src/kinetic.h`](src/kinetic.h) | Revised effect calculations, Living Day and motion effects such as Orrery |
| [`src/recall.h`](src/recall.h) | Validates the [`recall` command](../docs/interface.md#group-settings-and-overrides) for clients that send the group settings and individual overrides together |
| [`src/fwcheck.h`](src/fwcheck.h) | Timing of checks after router connections and failed requests |
| [`src/updatepearl.h`](src/updatepearl.h) | The light pattern during a firmware transfer |
| [`src/compose.h`](src/compose.h) | Puts the effect, a cue and the comet into one frame, and blurs motion on a long stick |
| `src/net.*` | Wi-Fi: setup network, joining, hosting with no router, `sticks.local`, packets between sticks |
| `src/web.*` | Serving the app, HTTP requests and the WebSocket |
| `src/pair.*` | Giving a new stick the Wi-Fi login |
| `src/audio.*`, [`src/ear.h`](src/ear.h) | The microphone, and what a stick can tell about music from it |
| [`src/live.h`](src/live.h), `src/liveplay.*`, [`src/livewire.h`](src/livewire.h) | Live: the show made from the microphone ([`live/`](live/)) |
| [`src/parade.h`](src/parade.h), `src/paradeplay.*` | Songs, the show effects and the pads ([`parade/`](parade/)) |
| [`src/songfile.h`](src/songfile.h), `src/songstore.*` | Songs kept in the stick's own storage |
| [`src/score2.h`](src/score2.h) | The second kind of song. Only built in when a build holds such songs |
| [`src/gamecore.h`](src/gamecore.h), [`src/gamehost.h`](src/gamehost.h), `src/gameplay.*` | Games: the rules and drawing, the room and scores, and this stick's part ([Games](../docs/games.md)) |
| `src/fwupdate.*`, `src/fwsig.*`, [`src/fwkey.h`](src/fwkey.h), `src/fwselftest.*` | Updates from sticks.party: looking, downloading, the signature check, the release key's public half, and the step back ([Updates](../docs/updates.md)) |
| `src/frames.*`, `src/livestream.*` | Frames from a computer ([Light shows](../docs/light-shows.md)). `frames` has no hardware in it |
| `src/dmx.*`, `src/dmxpacket.*` | A lighting desk: Art-Net and sACN, Desk mode, the two fixture modes ([interface](../docs/interface.md#lighting-desks)). `dmxpacket` has no hardware in it |
| [`lib/micro-ecc/`](lib/micro-ecc/) | The signature maths, from the [micro-ecc](https://github.com/kmackay/micro-ecc) project, under its own licence |
| [`tools/embed_web.py`](tools/embed_web.py) | Packs the app into the firmware |
| [`tools/wifi_default.py`](tools/wifi_default.py) | Builds in a Wi-Fi login when asked to |
| [`tools/parade_bake.py`](tools/parade_bake.py), [`tools/songs_send.py`](tools/songs_send.py) | Checks song files and packs them, and sends them to a stick |
| [`tools/send_test_dmx.py`](tools/send_test_dmx.py), [`tools/send_test_frames.py`](tools/send_test_frames.py) | Send a stick what a lighting desk or a show computer sends |
| [`tools/libm_iram.py`](tools/libm_iram.py) | Keeps the per-pixel maths in fast memory |
| [`test/`](test/) | The tests |
| [`platformio.ini`](platformio.ini) | Board, libraries and build settings |

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>
