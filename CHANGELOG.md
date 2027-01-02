# Changelog

What changed in each version of the Sticks! firmware and app, newest first.

<p align="center">
  <a href="./">Sticks!</a>
  &nbsp;·&nbsp; <a href="app/">App</a>
  &nbsp;·&nbsp; <a href="firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="docs/interface.md">Interface</a>
</p>

<p align="center"><img src="docs/images/strip.svg" alt="" width="100%"></p>

## How to read this

- The app is part of the firmware, so one version number covers both.
- "Test" marks a version published as a pre-release. Sticks are only offered it if they were set
  to take test versions. See [Updates](docs/updates.md).
- The [releases page](https://github.com/cristiandominguezrl/sticks-/releases) has the firmware files,
  starting with 0.9.44. Version numbers that are missing here were never published.

## [0.9.52](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.52)

1 January 2027. Personal effects, and sticks with more memory to spare.

- A stick can hold up to 12 personal effects: effects made for one person, which the iPhone app saves on it. They stay on the stick through updates.
- More free memory, so a stick has more in reserve when several phones and a show use it at once. A stick that does run short skips some news for the pages instead of crashing.
- The logbook now notes how hard the LEDs work: their color, which part of the strip and how bright. Sticks that share with the dashboard show it there.
- Security: names and addresses that a stick reports can no longer put code into the control page.

## [0.9.51](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.51)

2026-12-30. Smoother shows from the Composer, steadier lights, and a microphone that misses no sound.

- Shows sent from the Composer look smoother: a stick holds each picture for a moment and shows them at an even pace, so uneven Wi-Fi shows less. This needs a Composer that sends its shows this way.
- Long sticks skip fewer pictures during a show.
- Lights no longer blink or show wrong colors, such as green pixels, while the Wi-Fi is busy. Long strips showed it most.
- The microphone no longer misses short pieces of sound while a stick is busy, so Auto DJ hears the tempo better.
- An update or song file that stops halfway no longer keeps a stick from answering: it gives up after 20 seconds of silence.

## [0.9.50](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.50)

2026-12-29. Restarts that finish, a way back to the Wi-Fi, and favorite songs.

- A stick whose microphone is on no longer crashes while it restarts, after an update or otherwise.
- A stick that loses its router keeps finding its way back: it no longer stays on a network of its own that nobody joined, and it joins again when its Wi-Fi is on but nothing comes through.
- Songs: tap the star beside a song to mark it as a favorite, and switch the list to Favorites to see and play only those. Favorites are kept on the phone or browser you marked them on.
- If a stick ever crashes, its system information now says where.

## [0.9.49](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.49)

2026-12-29. A stick plays a full scored song by itself, a new Auto DJ, Dark Room and Align.

- A stick can now play a full scored song by itself: the score player is built into every firmware, for songs put into the stick's own storage.
- Scores can place light on named sticks and at true heights on both wood and PVC sticks, so a line stays level across a mixed row.
- New in scores: dotted fills, single lights that twinkle on their own clocks, and rings that taper and tilt.
- Dark Room, a new family of twelve effects that start from black: Swell, Gather, Arch, Lighthouse, Unison, Morse, Plumb, Loom, Arrival, Duet, Shutter and Flashbulbs. They draw in white and one or two colors, or in the color you choose.
- Two new effects that follow the music, Blackout and Surge. The app marks the effects with quick flashes (Shutter, Flashbulbs and Surge) with "Flashes".
- Auto DJ is new. A stretch of music keeps one family of looks and two colours, and every 8 bars brings a new variation of it, so it changes with the music instead of every few seconds.
- Six families made for it: Heartbeat, Rings, Tide, Comets, Weave and Bursts, six variations each. Each look answers the kick, the clap and the hats separately, on black.
- Small music gets a small look, big music a big one, and the flash of the whole line is kept for a drop.
- Auto DJ's hits land on the beat: the listening stick tells the group each beat's kick, clap and hat ahead of time.
- Align: line the sticks up by eye in the app. Each stick keeps where its lights are, and level lines and scores use it.

## [0.9.47](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.47)

2026-12-29. A guard before the LEDs, and a restart if a stick hangs.

- A value an effect gets wrong now gives a dark LED, never a white one. This is the kind of fault behind the white flashes that 0.9.46 fixed in Confetti, now caught for every effect.
- A stick that is off no longer works its effect out, and sends its dark strip twice a second.
- A stick whose main loop stops restarts by itself after 30 seconds. Where it was shows in the system information.

## [0.9.46](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.46)

2026-12-28. A fix for Confetti.

- Confetti no longer flashes a short white ring now and then, which also showed on sticks that were off.

## [0.9.45](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.45)

2026-12-28. Accounts, and control from anywhere.

- A stick can be linked to your Sticks! account: open Sticks, then Account, and tap the three colors the stick shows.
- Your account page on sticks.party shows your linked sticks and when each was last on.
- Remote Control: with version 1.1 of the iPhone app you can control linked sticks from anywhere: on and off, effects, color, brightness and speed.
- To set up Remote Control, tap a stick's colors once in the iPhone app at home, even if you linked it before. One such stick reaches its whole group while it is online. Set up two in each group: a busy stick can be slow to connect, and the other one steps in.
- A linked stick reports to sticks.party about twice an hour. A stick that is not linked sends no reports.
- A newly flashed stick starts with 600 LEDs, for two LED strips.
- On Effects, the list no longer shows through around the sticks and the name of the effect.

## [0.9.44](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.44)

2026-12-25. A security update.

- A stick now answers only its own app, the iPhone app and devices on the same network.
- A web page from anywhere else can no longer read or change your sticks.

## 0.9.43

2026-12-25. The iPhone app's look in a browser.

- In a browser, the app has the iPhone app's look, in light and dark.
- The fourth tab is Sticks: your sticks, their order and their group in one place.
- To the beat on Effects lets any effect move with the music.
- Stick numbers have two digits everywhere.

## 0.9.42

2026-12-23. Original pads, five games.

- Live pads play the original Charge, Fireworks, Storm and Comet again.
- Three more games run on the sticks: Up and Over, Baton and Bonfire.
- All shows every effect in one list, grouped by family. Favorites and Scenes are gone.
- The tab bar is fully visible when the app opens from the Home Screen.
- A second phone keeps control of the lights while another phone plays a song or a game.
- A stick hosting its own Wi-Fi finds the home router again on any channel.

## 0.9.41

2026-12-23. Faster startup.

- The app opens straight to Effects, with no splash screen or page fades.
- The app downloads fewer files and reuses them on repeat visits.
- Navigation stays available while sticks connect. Lighting controls show the actual settings once the stick replies.

If the app takes too long to load, tap Reload. Open [Updates](docs/updates.md) for installation steps.

## 0.9.40

2026-12-23. The controller app and reconnect checks.

- The app shows Update when a stick needs new firmware, including when a missing stick rejoins.
- Effects puts brightness, speed and color below the grid, with Favorites, Scenes and individual stick controls.
- Live has six customizable pads, a slower Comet, new Fireworks and Storm, and access to your stored scores.
- Settings adds clearer stick ordering, light signals and troubleshooting. Games keeps names, tutorials and scores.

Sticks check again after joining a router. The app offers the update when the eligible
sticks are online. Review the list and confirm before they restart one at a time.
See [Updates](docs/updates.md) for older controllers and builds with songs in firmware.

## 0.9.37

2026-12-15. The first regular release.

- One-tap firmware updates from the app, for every stick in every group
- Songs are kept on the stick and stay through updates
- A new version that fails to start goes back to the old one

## 0.9.36 (test)

2026-12-15

- One tap updates every stick, in every group

## 0.9.35 (test)

2026-12-15

- Test build for updating a whole set in one tap

## 0.9.34 (test)

2026-12-15

- Songs are kept on the stick and stay through updates
- A stick with songs in its firmware is not updated until they are stored
- Fixed: the step back to the old version could be switched off by mistake

## 0.9.33 (test)

2026-12-14

- Fixed: sticks could not find sticks.party on some routers
- Fixed: an update sent from the phone was refused
- A download that stops says so right away
- Fixed: a false "went back to the old version" note

## 0.9.32 (test)

2026-12-14

- Fixed: the Update screen stayed on Restarting after the stick was back
- The Update screen finds a new version when it opens
- Reloading the page during an update no longer loses it

## 0.9.31 (test)

2026-12-14

- Fixed: sticks refused every update
- Sticks reach sticks.party more reliably

## 0.9.30 (test)

2026-12-14

- One-tap firmware updates from the app

## 0.9.28 (test)

2026-12-14

- Games on the sticks, with no computer: Puff and Stick the Landing
- A Games tab in the app. Anyone on the same Wi-Fi can join from their phone
- Solo, Versus and Together for each game, and a tutorial played on a real stick
- A player can pick the stick to play on
- Tonight's scores and wins, and a house record for each game kept on every stick
- Arcade sounds made in the page

## 0.9.21 (test)

2026-12-13

- One firmware and one app for every stick, long or short
- A Live tab: eight pads played by hand over whatever the sticks show
- Songs played by the sticks: the sticks play a song's light cues while a phone plays the music
- Live: with the microphone on, the listening stick makes up a show from the music, with 21 show effects
- With no router, an iPhone on the sticks' Wi-Fi keeps its mobile data
- The app is at `http://sticks.local` with a router and without

## 0.9.18 (test)

2026-12-13

- New effect: Celebrate, fireworks drawn for a long stick

## 0.9.17 (test)

2026-12-13

- Living Day redrawn as a few shapes of light over a dark stick, for what a long stick can show

## 0.9.16 (test)

2026-12-12

- New effect: Living Day, which follows the time of day
- A stick knows the time of day, from the internet or from a phone

## 0.9.14 (test)

2026-12-01

- Groups: sticks split into sets that each have their own look
- One way to pick sticks and move them between groups
- A stick remembers the group it was lent from
- DMX: each stick is a fixture for a lighting desk, over Art-Net or sACN
- No router: one stick makes the Wi-Fi and the others join it
- Up to 32 sticks on one network
- Light shows sent frame by frame from a computer

## 0.9.13-norouter-10 (test)

2026-12-01

- No router: with no saved Wi-Fi in range, one stick makes the set's own Wi-Fi
- A "No router" choice when setting up a new stick
- New sticks can be added while a stick hosts
- Fixed: two faults in the Wi-Fi scan

## 0.9.13-dmx (test)

2026-11-30

- Lighting desks: each stick takes its channels by Art-Net or sACN
- Desk mode per stick: Off, Auto or Desk
- Two fixture modes, of 11 and 13 channels
- Fixture files for grandMA, Open Fixture Library and QLC+

## 0.9.13 (test)

2026-11-29

- Speed 0 freezes every effect
- Livelier holiday effects
- Brightness works over its whole range on a stick at its power limit

## 0.9.12 (test)

2026-11-29

- Higher current limits

## 0.9.11 (test)

2026-11-29

- Sticks draw faster

## 0.3.0 and 0.2.0 (test)

2026-11-24

- The first published builds: effects, Wi-Fi setup, the app served by the sticks, and sticks in step with each other

<p align="center"><img src="docs/images/strip.svg" alt="" width="100%"></p>
