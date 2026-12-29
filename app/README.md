# Control app

The web app that controls the sticks from a phone.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <b>App</b>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>

## The iPhone app

[Sticks! Party](https://apps.apple.com/us/app/sticks-party/id6851363504) on the App Store has the
same four tabs, finds the sticks by itself and has demo sticks to try. It is free and needs iOS 17
or later. Its source is not in this repository. This page is about the web app.

## Open the app

Join the sticks' Wi-Fi and open [http://sticks.local](http://sticks.local) on your phone.
You can save the page to your home screen. The sticks serve the app over Wi-Fi, so you can
control them without internet access. The app is part of the firmware.

The app opens directly on Effects. While it says **Connecting…**, you can change tabs.
The controls appear when the stick sends its settings. If the connection stalls, tap **Reload**.

For a new stick, join its own network first. The name is `Setup new stick` and four characters,
such as `Setup new stick 548C`. Pick the Wi-Fi to use, enter
the password, then join that network on the phone. The [No router](../docs/no-router.md)
option lets a stick make a network for up to five sticks. After setup, the bottom bar leads
to Effects, Live, Games and Sticks.

## Effects

Effects is one list, grouped by family. Tap a family's name to jump to it, use the arrows to step
to the next effect, or tap the magnifying glass to search. Brightness, To the beat, and Speed and
color sit above the list. The preview draws the sticks from their settings and LED counts. It
does not measure the lights.

| Family | What is in it |
| --- | --- |
| Favorites | Twelve to try first. The app picks them; they are also in their own families |
| Classics | 21 effects such as Rainbow, Comet, Ping Pong and Fire |
| Kinetic | Six moving drawings that use the whole row of sticks |
| Dark Room | Twelve effects that start from black, in white and one or two colors |
| Holidays | Seven calm scenes for low light |
| Show | The 21 looks that light shows and Auto DJ are made of |
| Home | Living Day, which follows the time of day |
| Follows the music | Auto DJ and nine effects that move on the beat |

Every effect is described on the [effects page](../docs/effects.md). To the beat makes any effect
move with the music that the listening stick hears.

Tap one or more sticks in the preview to adjust just those sticks. If a selection goes
offline, edits wait for it to reconnect or for you to choose another target. Sync and
To the beat apply to the whole group. Sync comet tests the timing temporarily.

### Manage sticks and groups

Open the Sticks tab to see which sticks are online,
add a new stick or check an individual stick. Tap Flash it to identify one. Its page also
shows the name, number, LED count, strip direction, signal, firmware and
[lighting desk settings](../docs/dmx.md).

Use Move to group to create a group or move sticks between groups. Each group has its own
look, order and clock. Switch groups at the top. A borrowed stick remembers its previous
group so you can send it back. Everything off and Everything on apply across groups.

### Link sticks to your account

Tap Account in the Sticks tab and pick a stick you can see. It shows three colors, and the app asks
which is at the top, in the middle and at the bottom. Add more sticks if you like, then continue on
sticks.party, where you sign in and link them. A linked stick reports how it is used until you
unlink it. It needs firmware 0.9.45 and a Wi-Fi with
internet. What travels is in [the interface document](../docs/interface.md#linking-a-stick-to-an-account).

## Live

Live opens with eight pads in a fixed order. They work with or without a song.

| Row | Left | Right |
| --- | --- | --- |
| 1 | Hold Charge, then release to launch it | Tap Fireworks for a volley across the group |
| 2 | Hold Storm for white and gold sparks | Tap Comet twice to overlap the trails |
| 3 | Hold Blackout to darken the underlying lights | Hold Sides to alternate between the two halves of the group |
| 4 | Hold Blinders for steady warm white | Tap Kick for a short pulse |

The pads can no longer be rearranged. Old links to the Live pads page open Live.
See [the pads](../firmware/parade/#the-pads) for what each one does on the sticks.

### Songs

Tap Songs to see the light scores stored on the sticks. The released firmware includes no
recordings or scores. [Install scores](../firmware/parade/) separately. Scores in the sticks'
own storage survive firmware updates.

In Audio, choose Play audio to match a recording on the phone or Lights only to run a score
without a recording. Add music files matches several at once. Check files finds missing
copies. Use Speaker delay if a wireless speaker plays late. Crossfade blends songs over
three or six seconds. Stop Live ends playback and clears pad effects.

Recordings, playback preferences, the song list and pad assignments are local to the browser
and address. Keep using the same browser and address after an update.
An IP address and `sticks.local` have separate storage. Clearing site data can remove saved
recordings. An offline copy of a recording still needs a connection to the sticks to play
with the lights.

## Games

Choose a name and color in Games. Open a game to learn it,
practice or play. The sticks host Puff, Stick the Landing, Up and Over, Baton and Bonfire. Other games can appear when a
computer on the same network runs Sticks! Games. Scores
opens the score tables. See the [games guide](../docs/games.md).

## Sticks

The fourth tab shows every stick, with the pages below.

| Page | What it does |
| --- | --- |
| Network | Check signals, change saved Wi-Fi or set up Away Wi-Fi for the sticks |
| Firmware | Check for a new version, read the release notes and follow each stick through the update |
| Set the order | Match each stick to its color and dark bands. Tap to identify one. Press and hold a stick to pick it up, then drag it to its place, or use Move left and Move right. Undo takes a change back. Test the result. |
| Help | Match a light pattern to its meaning or work through a connection problem |

The restart button on the Sticks tab restarts the connected sticks of the selected group.

### Firmware updates

A stick checks for new firmware when it joins or rejoins a router with internet access.
The app also checks when you open it or a stick comes back online.

1. Look for **Update available**. It shows the version and either the stick's name or
   the number of sticks ready for the update.
2. Tap **Update**, review which sticks will restart and confirm. A check on its own leaves
   the lights running.
3. Keep the app open and the sticks powered as each one restarts. If the update pauses,
   choose **Resume** when the remaining sticks are online.

Tap **Later** to hide the notice for this visit. You can still open Sticks → Firmware.
A stick that was off can prompt you when it returns. The app keeps the notice out of the
way during playback and games. See [Updates](../docs/updates.md) for older firmware and
sticks without internet access.

### During a light show

A computer can send a live light show to some or all of the sticks
([Light shows](../docs/light-shows.md)). While a show is playing, the app pauses controls
that would change the lights. The Sticks tab and Help stay available. End the show before starting
a firmware update.

## Try it without sticks

A small program in `mock/` pretends to be a set of sticks. It serves the app and answers the way
real sticks are meant to. It needs Node 18 or newer and nothing else.

```sh
cd app
npm start
```

Then open http://localhost:8794/. There are ten simulated sticks. Stick 9 takes seven seconds to
answer and stick 7 never does, so the screens for a slow and a missing stick can be seen.

To open it from a phone on the same Wi-Fi as the computer:

```sh
npm run start:lan
```

Then go to `http://<the computer's address>:8794/` on the phone.

### Try a returning stick

Run this in `app/` to simulate two sticks online and one missing. It uses local test
versions. No real stick or release server is involved.

```sh
node mock/server.mjs --port 8795 --sticks 3 --missing 3 --slow 0 --update 0.9.45
```

Open [the app](http://localhost:8795/) and update the two online sticks. Then open
[the simulator controls](http://localhost:8795/mock) in a second tab. Choose A missing
stick comes back. Return to the app and check that the offer now names the third stick.

### The `/mock` page

http://localhost:8794/mock is a page of links that change what the simulated sticks do. It is
not part of the app. Each link takes effect at once and returns to the same page.

| Link | What it does |
| --- | --- |
| Power everything on again (one slow, one missing) | Starts over as at launch |
| Power everything on, all answer | Starts over, and the missing stick answers too |
| Start over: one stick on the Wi-Fi, nine new sticks nearby | The state just after the first stick is set up, ready to add the rest |
| Start over: a new stick serving its own setup Wi-Fi | Shows the Setup screen |
| Stick 3 stops responding | One stick goes missing |
| A missing stick comes back | The first missing stick answers again |
| Two new sticks appear nearby | Two sticks wait to be added in Manage sticks |
| Cut the connection to every phone | The app loses its connection and reconnects |
| A show plays on every stick | Every online stick reports `stream: true`, as during a show from Sticks! Composer. The app pauses its controls |
| A show plays on sticks 1 to 4 | Only those sticks report it |
| The show ends | Every stick reports `stream: false` |
| Commands received | The list, as JSON, of the commands the phones sent since the simulated sticks started. Use this to check that a paused app sends no lighting commands. A second link clears it |

The same can be done without the page, for a script: `/mock/show?on=1` starts a show on every
online stick, `/mock/show?on=1&slots=1,2,3,4` on those sticks only, `/mock/show?on=0` ends it,
`/mock/log` lists the commands received and `/mock/log?clear=1` clears the list. Add `json=1` to
`/mock/show` to get an answer in place of a redirect back to the page. Like the firmware, the
simulation sends the list of sticks to every phone at most four times a second.

### Options

`npm start` runs `node mock/server.mjs`. Options can be added when running it directly:

```sh
node mock/server.mjs --port 8795 --sticks 6
```

| Option | Default | What it does |
| --- | --- | --- |
| `--port` | `8794` | The port to serve on |
| `--sticks` | `10` | How many sticks there are |
| `--missing` | `7` | Numbers of the sticks that never answer, separated by commas. `0` for none |
| `--slow` | `9` | Numbers of the sticks that take seven seconds to answer, separated by commas. `0` for none |
| `--pending` | `0` | How many new sticks are waiting nearby at the start |
| `--fresh` | off | Start with one stick on the Wi-Fi and the rest nearby, waiting to be added |
| `--setup` | off | Start with one new stick serving its own setup Wi-Fi |
| `--lan` | off | Listen on every network interface, so a phone on the same Wi-Fi can open it. Without it, only this computer can |
| `--update` | simulated version | Use `--update 0.9.45` to try the update prompt and restarts locally |
| `--group2` | none | Comma-separated stick numbers to place in a second group. Use `--group3` for a third. |
| `--big` | none | Comma-separated stick numbers to simulate as longer strips |
| `--songs` | `2` | How many test songs the Live tab lists |
| `--hits` | `8` | Advertise the eight original pad effects. Use `4` or `12` to simulate older controllers. |
| `--no-hits` | off | Leaves the pads out of the Live tab, as older firmware does |
| `--gamesim` | none | The path of the games program built from the firmware's own game code, so the Games tab works. See [Games](../docs/games.md#try-it-without-sticks) |
| `--gamesticks` | the sticks that are on | How many sticks the games get, all in one group. Without it: the mock's own sticks, each in its group |

## Source and checks

The simulator serves the HTML, CSS and JavaScript from `web/` directly.
The [firmware build](../firmware/#building-it-yourself) combines the stylesheets in page order
and bundles the JavaScript modules. A change to either file gives it a new URL. The phone
can reuse unchanged files while checking the page for updates each time.

| File | Contents |
| --- | --- |
| `web/index.html`, `web/css/`, `web/js/app.js` | Screens, controls, navigation and dialogs |
| `web/js/routes.js` | Page addresses shared with the mock server |
| `web/js/viewport.js` | Keeps the bottom bar within the visible window when the phone rotates or the app reopens |
| `web/js/store.js` | State, controller connections and updates. See [Interface](../docs/interface.md) |
| `web/js/update-watch.js` | Checks after a connection, a change to the list of sticks or a return to the app |
| `web/js/effects.js`, `web/js/fx2.js`, `web/js/kinetic.js`, `web/js/darkroom.js` | Effect calculations |
| `web/js/showfx.js`, `web/js/showlib.js` | Show effects for songs and live playback |
| `web/js/live.js`, `web/js/live-storage.js` | Pads, playback and saved libraries |
| `web/js/pad-layout.js`, `web/js/pad-feedback.js`, `web/js/hits.js` | Pad assignments, gestures and animations |
| `web/js/games.js`, `web/js/gsound.js` | Games and sound |
| `web/js/guide.js`, `web/js/signals.js`, `web/js/help.js` | Status light illustrations and troubleshooting |
| `web/js/views.js`, `web/js/luminous.js`, `web/js/sprites.js` | Stick previews |

Run these checks from the repository root with Node 22.22 or newer and a C++ compiler.
The group test briefly starts a local server. The recall test uses ArduinoJson headers
from the [firmware build](../firmware/#building-it-yourself). Set `ARDUINOJSON_DIR` if those
headers are outside the default build folder.

```sh
for t in app/test/*.mjs; do node "$t" || exit 1; done
node firmware/test/parade/pads.mjs
bash firmware/test/compose/run.sh
bash firmware/test/recall/run.sh
```

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>
