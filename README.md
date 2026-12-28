<p align="center">
  <a href="https://sticks.party"><img src="docs/images/banner.svg" alt="Sticks! Let Sticks! light up your dark. Fun for parties!" width="100%"></a>
</p>

<p align="center">
  PVC pipes wrapped in LED strip, each with its own small controller,<br>
  all on one Wi-Fi, all controlled together from a phone.<br>
  <a href="https://sticks.party">sticks.party</a> &nbsp;·&nbsp; <a href="docs/website.md">How to use the website</a>
</p>

<p align="center">
  <b>Sticks!</b>
  &nbsp;·&nbsp; <a href="app/">App</a>
  &nbsp;·&nbsp; <a href="firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="docs/interface.md">Interface</a>
</p>

<p align="center"><a href="https://github.com/cristiandominguezrl/sticks-/actions/workflows/checks.yml"><img src="https://github.com/cristiandominguezrl/sticks-/actions/workflows/checks.yml/badge.svg" alt="Checks"></a></p>

<p align="center"><img src="docs/images/strip.svg" alt="" width="100%"></p>

## Get the iPhone app

<p align="center"><a href="https://apps.apple.com/us/app/sticks-party/id6851363504"><img src="https://sticks.party/brand/app-store-badge.svg" alt="Download on the App Store" height="48"></a></p>

Sticks! Party is free, for iPhones with iOS 17 or later. It finds the sticks on your
Wi-Fi. With it you can:

- Pick effects, set the color, speed and brightness, or let the sticks follow the music.
- Play the Live pads and light shows, and use phones as controllers for the games.
- Add, name and group sticks, set their order and update their firmware.
- Set up sticks for a lighting desk.

No sticks yet? The app has demo sticks to try. Games need real sticks.

## Control via webapp

On any other phone, a tablet or a computer, join the sticks' Wi-Fi and open
[http://sticks.local](http://sticks.local). The sticks serve this app themselves, so there is
nothing to install and the lights work without the internet. You can save it to your home screen.

| Tab | What to try |
| --- | --- |
| **Effects** | Pick an effect from one list, grouped by family. Brightness, speed and color sit above the list, and To the beat lets any effect move with the music. |
| **Live** | Tap Comet, launch Fireworks or hold Storm on the [eight pads](firmware/parade/#the-pads). Open Songs to play a light score with music from your phone. |
| **Games** | Play Puff, Stick the Landing, Up and Over, Baton or Bonfire using phones as controllers. The sticks run the [games](docs/games.md) themselves. |
| **Sticks** | See every stick, set their order, change one stick or its group, and manage Wi-Fi and firmware. |

When a stick joins or rejoins a router with internet, it checks for new firmware. Open the app
and tap **Update** to review the list of sticks. When you confirm, the app updates them one at
a time. If a stick is off, you can update it when it comes back. See [Updates](docs/updates.md).

<p align="center">
  <a href="docs/effects.md"><img src="docs/images/effects/relay.gif" alt="Relay on six sticks" width="113"></a>
  <a href="docs/effects.md"><img src="docs/images/effects/snake.gif" alt="Snake on six sticks" width="113"></a>
  <a href="docs/effects.md"><img src="docs/images/effects/pingpong.gif" alt="Ping Pong on six sticks" width="113"></a>
  <a href="docs/effects.md"><img src="docs/images/effects/ripple.gif" alt="Ripple on six sticks" width="113"></a>
  <a href="docs/effects.md"><img src="docs/images/effects/fire.gif" alt="Fire on six sticks" width="113"></a>
  <a href="docs/effects.md"><img src="docs/images/effects/stack.gif" alt="Stack on six sticks" width="113"></a>
</p>

These animations show six of the [effects](docs/effects.md) on six simulated sticks. The app has
more than sixty.

To try the app without hardware, run these commands with Node 18 or newer.

```sh
cd app
npm start
```

Then open [http://localhost:8794](http://localhost:8794). Of ten simulated sticks, one answers
slowly and one is missing. See the [app guide](app/README.md) for more ways to try it.

<p align="center"><img src="docs/images/strip.svg" alt="" width="100%"></p>

## Synchronized fun, no wires!

- Each stick has an Adafruit Sparkle Motion Mini (ESP32) driving its LED strip.
- All sticks join one Wi-Fi network. Up to 5 sticks need nothing else: one stick makes the Wi-Fi
  and the others join it ([No router](docs/no-router.md)). A router supports up to 32 sticks.
- Every stick keeps the same clock, so an effect fires on all of them at the same moment.
- The first stick is set up through its own Wi-Fi. New sticks nearby call out by radio, and the
  sticks already set up give them the login when you add them.
- A lighting desk can drive them as fixtures, over Art-Net or sACN ([DMX](docs/dmx.md)).
- A computer can send them a light show, frame by frame ([Light shows](docs/light-shows.md)).
- Linked to a Sticks! account, a stick shows up on your account page, and an iPhone can control it
  from anywhere ([Control from afar](far/)). This needs version 1.1 of the iPhone app.
- Coming soon: Sticks! Composer, a Mac app that writes and plays those shows, and an integration
  for Home Assistant. Neither is available yet.

<p align="center"><a href="docs/no-router.md"><img src="docs/images/no-router/hosting.svg" alt="With no router, stick 1 makes the Wi-Fi and up to four more sticks and three phones join it" width="100%"></a></p>

How the app and a stick talk is written down in [`docs/interface.md`](docs/interface.md).

<p align="center"><img src="docs/images/strip.svg" alt="" width="100%"></p>

## But you can build your own!

The current version is [0.9.45](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.45),
with the web app inside the firmware. See the [changelog](CHANGELOG.md) for what changed
in each version and [firmware](firmware/#putting-a-released-version-on-a-board) for first-time installation.

| | Folder | Where it stands |
| --- | --- | --- |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`app/`](app/) | The control app. The sticks serve it, and it runs against simulated sticks too |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`docs/website.md`](docs/website.md) | How to use sticks.party: updating, setup, parts, print files and fixture files |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`firmware/`](firmware/) | Effects, Wi-Fi, the app and synchronization within each group |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`fleet/`](fleet/) | Linking sticks to accounts, their reports, and the page that shows them |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`far/`](far/) | The relay between a phone away from home and a linked stick |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`docs/updates.md`](docs/updates.md) | Signed updates from sticks.party. The app asks before installing |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`docs/games.md`](docs/games.md) | Five games run on the sticks. Two phones playing against each other have not been tested |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`docs/interface.md`](docs/interface.md) | The interface between app and stick, desks and show computers |
| <img src="docs/images/slip-working.svg" alt="Working" height="26"> | [`docs/light-shows.md`](docs/light-shows.md) | Light shows from a computer. Run on three sticks, on a router and with no router |
| <img src="docs/images/slip-building.svg" alt="In progress" height="26"> | [`firmware/parade/`](firmware/parade/) | Stored light scores and Live pads. The latest pad animations still need a visual check on the strips |
| <img src="docs/images/slip-building.svg" alt="In progress" height="26"> | [`docs/no-router.md`](docs/no-router.md) | Wi-Fi hosted by one of up to five sticks. Games and updates in this mode have not been tested |
| <img src="docs/images/slip-building.svg" alt="In progress" height="26"> | [`docs/dmx.md`](docs/dmx.md), [`fixtures/`](fixtures/) | DMX from a lighting desk. Three sticks received DMX from a test script. A physical desk has not been tested |
| <img src="docs/images/slip-building.svg" alt="In progress" height="26"> | [`hardware/`](hardware/) | Parts list for the PVC stick. The print files are on sticks.party. Build guide and wiring to come |

## Contributing

New and changed pages follow [`docs/style.md`](docs/style.md).

## Licence

- Code: MIT, see [`LICENSE`](LICENSE).
- 3D print files, drawings and guides: CC BY-SA 4.0, see [`hardware/LICENSE.md`](hardware/LICENSE.md).
- The Sticks! name and logo are not covered by these licences. If you publish a changed version,
  give it its own name and logo.
- The App Store badge belongs to Apple and is not covered by these licences. The page loads it
  from sticks.party; there is no copy in this repository.

Apple and the Apple logo are trademarks of Apple Inc., registered in the U.S. and other
countries. App Store is a service mark of Apple Inc.

<p align="center">Made by <a href="https://cristiandominguez.com">Cristian Dominguez</a></p>

<p align="center"><img src="docs/images/strip.svg" alt="" width="100%"></p>
