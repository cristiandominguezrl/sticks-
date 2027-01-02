# Interface

The messages the phone app and a stick send each other.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <b>Interface</b>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Overview

<p align="center"><img src="images/firmware/who-talks.svg" alt="The phone talks to one stick over a WebSocket and HTTP. That stick talks to the other sticks by UDP broadcast. A firmware update is posted from the phone straight to each stick." width="100%"></p>

- The app talks to one stick at a time: at first the stick that served it, or, to control another
  [group](#groups), a stick in that group. That stick passes commands on to the others.
- One WebSocket carries live state and commands. Plain HTTP is used for Wi-Fi setup, firmware
  updates and storing songs.
- Every stick is in one [group](#groups). The sticks of a group share one scene. A stick may also
  hold `own` values that replace single settings for that stick only.
- Programs other than the app (Home Assistant and Sticks! Composer, both coming soon) find the sticks and their groups
  by [mDNS](#finding-sticks).
- There is no login or PIN: anyone on the Wi-Fi can control the sticks.
- All messages are JSON text.

This page describes firmware 0.9.45. See [the firmware](../firmware/src/web.cpp) for the
controller implementation and [the mock server](../app/mock/server.mjs) for the simulated
sticks. The interface is version 2. Older controllers may omit newer fields.

How sticks talk to each other (heartbeats on UDP port 4877) is not part of this interface. It is
described in the [firmware page](../firmware/README.md#how-sticks-work-together).

## State

`GET /api/system` and the `hello` message return the whole state. This example shows a subset of the fields.

```json
{
  "api": 2,
  "build": "93568e0241",
  "mode": "run",
  "self": "a0b76530c1f4",
  "group": { "id": "main", "name": "Sticks", "leader": "a0b76530c1f4" },
  "groups": [ { "id": "main", "name": "Sticks", "sticks": 1, "online": 1 } ],
  "scene": {
    "rev": 7, "on": true, "effect": "rainbow", "color": "auto", "brightness": 0.85,
    "speed": 1, "sync": true, "audio": false, "audioSource": "a0b76530c1f4"
  },
  "sticks": [
    {
      "id": "a0b76530c1f4", "slot": 1, "name": "Stick 1", "online": true, "seenAgo": 0,
      "rssi": -48, "ip": "192.168.8.101", "fw": "0.9.45", "group": "main", "leds": 389, "direction": "up",
      "uptime": 2880, "restarts": 0, "own": { "color": "pink" }
    }
  ],
  "pending": [ { "id": "a0b76530c2aa", "rssi": 0 } ],
  "limit": 32,
  "full": [],
  "test": false,
  "network": { "ssid": "Sticks", "channel": 6, "address": "http://sticks.local" }
}
```

### Top level

| Name | Type | Meaning |
| --- | --- | --- |
| `api` | number | Version of this interface. Now `2`. `2` added [groups](#groups) and the `_sticks._tcp` [discovery record](#finding-sticks); a stick that sends `1` (or nothing) has no groups |
| `mode` | string | `"setup"` while the stick serves its own Wi-Fi network and waits for a login. Otherwise `"run"` |
| `self` | string | `id` of the stick that is answering |
| `group` | object | The group of the stick that is answering: `{ "id", "name", "leader" }`. Every command goes to this group. `leader` is the `id` of the stick that leads it. See [Groups](#groups). API 2 |
| `groups` | array | Every group heard of on the network, this one first: `{ "id", "name", "sticks", "online" }`, where `sticks` counts the known sticks in it and `online` those answering now. API 2 |
| `scene` | object | What the sticks of this group show together. See [Scene](#scene) |
| `sticks` | array | Every known stick on the network: first this group's, in line-up order, left to right; then the other groups' sticks, by group id and number. Includes sticks that are off but remembered. See [Stick](#stick) |
| `limit` | number | The most sticks one network holds, every group counted (32). From 0.9.14 |
| `full` | array | Sticks this one hears but has no room for, because it already knows `limit` sticks and all of them are on. Each is `{ "id", "name", "slot" }`. A stick here joins as soon as one of the others has been off for 6 seconds, and leaves this list when it has not been heard for 6 seconds. From 0.9.14 |
| `pending` | array | New sticks nearby that have no Wi-Fi yet. Each is `{ "id", "rssi" }`. The firmware always sends `rssi` as `0`, because it cannot measure it |
| `test` | boolean | `true` while line-up colors are on |
| `network` | object | See [Network](#network) |
| `fps` | number | How many times a second this stick updates its strip, measured over the last second. About 50 on a short stick; a strip of 1,000 LEDs takes 31 ms to send, so about 32 at most. Firmware 0.9.5 and later |
| `blur` | number | How many pictures, spread over one frame, are averaged into each frame the strip shows (motion blur). `1` on a short stick. Up to `3` on a long stick, fewer while working them out would slow the frame rate; Firmware 0.9.8 and later |
| `supply` | number | Current budget in milliamps |
| `webdog` | object | Local web server health checks, including `probes`, `misses` and `serverRestarts` |
| `mended` | number | Values the guard before the LEDs had to put right since the start. More than 0 means an effect went wrong; the LED stayed dark |
| `stopped` | object | Empty unless the stick ever restarted by itself after a hang or a crash. Then `at` is the part of the main loop it was in the last time (`lights`, `net`, `web`...) and `count` how many times it happened, and `crash` what is known about it: the reset reasons, the version, and for a crash in the program its task and addresses |
| `link` | object | How the link to the router has held since the start: `drops`, the Wi-Fi driver's `reason` for the last one, `radioStarts` (radio started afresh to get back) and `offMs` (how long the last loss took) |
| `log` | object | This stick's logbook, kept through restarts and updates: `on` and `lit` (seconds powered and seconds showing light, over its whole life), `fx`, `song`, `game` and `desk` (the lit seconds, by what was showing), `starts` (how many times it started, by cause: `power`, `restart`, `crash`, `brownout`, `other`) and `last` (the cause of this start). From 0.9.52 also `full`, `zones` and `levels`: how hard the LEDs worked. See [The logbook and check-ins](#the-logbook-and-check-ins). From 0.9.45 |
| `draw_ms` | number | How long this stick takes to work out one frame, in milliseconds, smoothed. Firmware 0.9.8 and later |
| `wire` | text | How the strip is sent: `dma` in one memory transfer, or `rmt` the older way, used only if the transfer fails. Firmware 0.9.51 and later |
| `newsSkipped` | number | How many pieces of news for the pages were skipped because memory was short, since the start. Firmware 0.9.52 |
| `stream` | object | Live frames on this stick: `{ "on", "frames", "dropped", "bad", "seq", "ago", "max" }`. See [Live frames](#live-frames). Firmware 0.9.1 and later |
| `dmx` | object | A lighting desk on this stick: `{ "state", "protocol", "universe", "address", "mode", "packets", "others", "bad", "polls", "ago", "channels" }`. See [Lighting desks](#lighting-desks). Firmware 0.9.13-dmx and later |
| `clock` | object | Living Day uses `known`, `now`, `source`, `zone`, `rule`, `minutes`, `day`, `wake` and `bed`. Wake and bed times use minutes from midnight, or `null` for the defaults. `known` is `true` when it has both the time and a time zone; `now` is seconds since 1970 or `null`; `source` is `"internet"`, `"phone"` or `"none"`; `minutes` is minutes since local midnight or `null`. Set with the `clock` command. From 0.9.15 |
| `show` | object | Songs and pads: the songs this stick has, the one playing, and the pads. See the `show` message below, and [Songs](../firmware/parade/). Also `stored` (`true` when the songs come from the stick's own storage), and then `crc` and `storedBytes`; `storeRoom`, the bytes of storage there are; `storeError`, why a stored file is not used. From 0.9.21; the storage fields from 0.9.34 |
| `live` | object | The show made from the microphone, for checking it from outside: whether this stick is listening, the tempo it hears and how sure it is, and the effect it has chosen. From 0.9.21. From 0.9.49 also `family`, `look`, `size` (0 small to 3 a landing), `scene` (0 still, 1 no kick, 2 a kick), `phrase`, and the counts of `kicks`, `claps` and `hats` this stick has drawn from |
| `game` | object | [Games on the sticks](#games-on-the-sticks): `{ "on", "host", "lanes", "sent", "ago", "shared", "learned", "records" }`. `on` is `true` while a game has this stick, `host` while this stick runs one; `records` holds the house record of each board. From 0.9.28 |
| `games` | string | The address of a games program on a computer, while one is on. See `POST /api/games`. From 0.9.22 |
| `mic` | object | The microphone, for checking it from outside: `status` (`off`, `on`, `failed`, `skipped`), loudness now and at its peak, the usual level, and the tempo heard. From 0.9.51 also `lost`, the pieces of sound (8 ms each) missed since the start, and `gap`, the longest wait between two readings of the microphone since this was last asked, in milliseconds |
| `build` | string | Which copy of the app this stick serves. The app reloads itself when it changes |

### Scene

The `scene` object describes the group's current lighting settings. Each stick can override
individual values in `own`. The app still reads this state and receives `scene` messages
when the lights change. Favorites and Scenes were browser features and are no longer in the app.

| Name | Type | Meaning |
| --- | --- | --- |
| `rev` | number | Goes up by one with every change. Between sticks, the highest wins |
| `on` | boolean | `false` when all sticks are switched off from the app |
| `effect` | string | One of the [effect IDs](#effect-ids). The time-based effect `livingday` needs the stick's clock and time zone. |
| `color` | string | `"auto"`, `"white"`, a palette id (`pink`, `yellow`, `cyan`, `lime`, `orange`, `violet`) or `"#rrggbb"` |
| `brightness` | number | 0.05 to 1 |
| `speed` | number | 0 to 2.5. At 0 the effect stands still, the same picture on every stick. With `audio` on the beats still show: the music effects keep reacting and the others keep swelling on each beat |
| `sync` | boolean | `true`: all sticks move together. `false`: each runs on its own |
| `audio` | boolean | `true` while audio reactive is on |
| `audioSource` | string or null | `id` of the stick that listens. In the firmware this is always the group's leader |

### Effect IDs

The [effect library](../app/web/js/effects.js) defines the IDs and color palette. In 0.9.45
the stick understands these values for `effect`.

| Type | IDs |
| --- | --- |
| Standard | `rainbow`, `comet`, `sparkle`, `breathe`, `wipe`, `fire`, `pulse`, `chase`, `wave`, `scanner`, `plasma`, `confetti`, `relay`, `snake`, `pingpong`, `ripple`, `rain`, `aurora`, `stack`, `stripes`, `livingday`, `celebrate` |
| Seasonal | `harvest`, `candle`, `halloween`, `christmas`, `snow`, `valentine`, `newyear` |
| Motion | `orrery`, `locksmith`, `murmur`, `counter`, `eclipse`, `imprint` |
| Music | `thump`, `meter`, `sparks`, `hop`, `beatrelay`, `beatripple`, `refrain` |
| [Microphone show](../firmware/live/) | `live` |
| Show effects | `s-wash`, `s-twinkle`, `s-pulse`, `s-chase`, `s-sweep`, `s-rise`, `s-ping`, `s-stack`, `s-checker`, `s-build`, `s-firework`, `s-helix`, `s-rain`, `s-towers`, `s-snake`, `s-shatter`, `s-ladder`, `s-tide`, `s-zipper`, `s-echo`, `s-sunrise` |
| Sync test | `insync`. The app now uses the temporary `sync-check` command so a test leaves the saved scene intact. |

### Stick

| Name | Type | Meaning |
| --- | --- | --- |
| `id` | string | The stick's Wi-Fi address as 12 hex digits. Never changes |
| `slot` | number | The number on the stick, 1 to 99. A stick takes the lowest free number when it first joins. `0` means not numbered yet. Numbers are for the whole network: two sticks never share one, even in different groups |
| `group` | string | The [group id](#group-id) of the stick's group. API 2 |
| `name` | string | Up to 20 characters. `"Stick 3"` unless renamed |
| `online` | boolean | `true` if the stick is answering now |
| `seenAgo` | number or null | Seconds since the stick was last heard. `0` when online. For a remembered stick that has not answered yet, the simulated sticks send `null` and the firmware sends the seconds since it started itself. Sticks do not know the date, so they never send timestamps |
| `rssi` | number | Wi-Fi signal strength in dBm. Closer to 0 is stronger |
| `ip` | string | The stick's address on the Wi-Fi |
| `fw` | string | Firmware version |
| `leds` | number | Number of LEDs on the strip, 1 to 1200 |
| `direction` | string | `"up"` if pixel 0 is at the bottom of the stick, `"down"` if it is at the top |
| `lights` | object | Where the stick's lights are, in millimetres: `{ "first", "length", "set" }`. `first` is the height of the first lit LED above the floor the stick stands on (a base that lifts the stick counts), `length` the lit length. `set` is `true` once they were set on this stick (the app's Align screen); until then they are the usual for its build, worked out from `leds`. A stick on firmware from before Align does not send it |
| `uptime` | number | Seconds since the stick started |
| `restarts` | number | Count of restarts. The firmware always sends `0`; a stick's own starts are counted in its `log` (top level) |
| `stream` | boolean | `true` while the stick shows live frames from a computer. Other sticks learn it from the heartbeat, so it can lag by half a second. Firmware 0.9.1 and later |
| `dmx` | object | The stick's desk setting: `{ "desk", "mode", "universe", "address", "auto", "state", "on" }`. `desk` is `"off"`, `"auto"` or `"desk"`; `mode` `"standard"` or `"extended"`; `address` the first channel; `auto` is `true` while that is the default for its number; `state` as in [Lighting desks](#lighting-desks); `on` is `true` while the desk decides what it shows. Firmware 0.9.13-dmx and later |
| `own` | object | Overrides of the group's `effect`, `color`, `brightness`, `speed` or `on` setting. Empty when the stick follows the group. A stick can stay on while the group is off, or off while the group is on. The individual power override ends on restart. |
| `from` | object or null | Previous group of a [borrowed stick](#lending-a-stick-and-sending-it-back) |

### Network

| Name | Type | Meaning |
| --- | --- | --- |
| `ssid` | string | Name of the Wi-Fi the stick uses. Empty in setup mode |
| `channel` | number | Wi-Fi channel |
| `address` | string | Where the app is served: `"http://sticks.local"` |
| `ap` | string | Setup mode only: name of the stick's own network, such as `"Setup new stick C1F4"`, or `"Setup Stick 5"` for a stick that has a number |
| `saved` | list of strings | Names of the networks saved on this stick, newest first. Passwords are never sent. The set's own network is not in this list |
| `own` | object | The set's own network for when there is no router, if one was made: `{ "ssid", "pass" }`. The only password a stick sends: the sticks made it up, and a phone needs it to join. From 0.9.14 |
| `hosting` | bool | This stick is hosting the set's own network, because none of its saved networks is in range. From 0.9.14 |
| `guests` | number | While hosting: the phones and sticks joined to it. From 0.9.14 |

## WebSocket

The app opens `ws://<stick>/ws?c=<clientId>`. `clientId` is a short id the app makes up for this
phone. When the connection opens the app sends `{"t":"hello","c":"p-3fa9c1"}` and the stick
answers with a `hello` that carries the whole state.

Every message has a `t` field that names its type. In 0.9.45, a message from the app may be
up to 6144 bytes. Keep messages for earlier releases within 2048 bytes.

### Stick to app

| `t` | Other fields | Meaning |
| --- | --- | --- |
| `hello` | `system` | The whole state, as in [State](#state). Sent when the app connects and in answer to the app's `hello`. The simulated sticks also send it to every phone when they are started again |
| `scene` | `scene`, `clear`, `by`, `seq` | The shared scene changed. `clear` lists settings that were removed from every stick's `own` |
| `sticks` | `sticks`, `full`, `group`, `groups`, `by`, `seq` | The list of sticks changed: one joined or went off, or a name, number, order, strip, group or `own` value changed, or a group was renamed, or a stick was left out for want of room. Carries the whole list, and `full`, `group` and `groups` as in [Top level](#top-level) |
| `stick` | `id`, `patch`, `why`, `by`, `seq` | Some fields of one stick changed. `why` is one of `joined`, `restarted`, `lost`, `restarting`, `updating`. Sent by the simulated sticks only. The firmware sends `sticks` instead |
| `pending` | `pending` | The list of new sticks nearby changed |
| `event` | `kind`, `id`, `cue`, `form` | `identify` and `fire` name a stick by `id`. `sweep` and `cue` apply to the group. `cue` gives the cue ID. For `celebrate`, `form` is the chosen pattern, 0 for a morning celebration or −1 if skipped. |
| `test` | `on` | Line-up colors were switched on or off |
| `beat` | `level`, `n` | The listening stick heard a beat, while audio is on. `level` is 0.6 to 1. `n` is the number of beats it has heard so far, counting up from 1 |
| `show` | `show` | Live state. The `songs` list includes ID, title and duration in milliseconds. `song`, `playing`, `epoch`, `clock` and `anchor` describe playback. Each entry in `hits` describes an available pad. See [Songs and Live pads](#songs-and-live-pads). |
| `ping` | `now` | Sent every 5 seconds. The app answers `{"t":"pong","now":123456}` with the same number, and reconnects after 15 seconds of silence |
| `ack` | `seq` | The command with this `seq` was understood |
| `nack` | `seq` | The command with this `seq` was not understood |

`by` and `seq` repeat the `clientId` and `seq` of the phone that made the change, so a phone can
tell its own change coming back from someone else's. The app shows its own change at once and
ignores older echoes. Both are absent when the change did not come from a phone.

Examples:

```json
{ "t": "scene", "scene": { "rev": 8, "on": true, "effect": "fire", "color": "auto", "brightness": 0.85, "speed": 1, "sync": true, "audio": false, "audioSource": "a0b76530c1f4" }, "clear": ["effect"], "by": "p-3fa9c1", "seq": 12 }
```

```json
{ "t": "event", "kind": "identify", "id": "a0b76530c1f4" }
```

```json
{ "t": "ack", "seq": 12 }
```

### App to stick

Every command carries a `seq`, a number the app counts up. The stick answers each with `ack` or
`nack`. In the examples `"…c1f4"` stands for a full 12-digit `id`.

A command is for the group of the stick that gets it. It may also carry `group`, a
[group id](#group-id): a stick in another group answers `nack` and does nothing. The app sends
`group` with every command to a stick that reports API 2, so a command never lands in the wrong
group after a stick was moved. `"all"` in `set`, `restart` and the commands without an `id`
(`global`, `match`, `sweep`, `cue`, `celebrate`, `test`, `level`, `sync-check`, `recall`, `order`, `renumber`) mean every stick of that group,
not of the network.

| `t` | Other fields | What it does | Example |
| --- | --- | --- | --- |
| `set` | `target`, `set` | `target: "all"` changes settings in the scene and removes them from every stick's `own`. `target: [ids]` changes them on those sticks only, in their `own`. `set` holds any of `effect`, `color`, `brightness`, `speed`. Also switches the sticks on if they were off. With `target: [ids]`, `set` may also hold `on`: `false` switches those sticks off by themselves, `true` switches them on. Changing `effect`, `color`, `brightness` or `speed` on a stick switched off by itself switches it on. Solo is two of these: `on: false` for the others, `on: true` for the one | `{"t":"set","target":"all","set":{"effect":"fire"},"seq":12}` |
| `global` | `set` | `set` holds any of `sync`, `audio`, `on` (all on or off) and `audioSource`. `on: true` also switches on every stick switched off by itself. The firmware ignores `audioSource` | `{"t":"global","set":{"sync":false},"seq":13}` |
| `match` | | Clears `own` on every stick of the group | `{"t":"match","seq":14}` |
| `useGroup` | `id` | Clears `own` on one stick, so it shows the scene again. An older name: it has nothing to do with [groups](#groups) | `{"t":"useGroup","id":"…c1f4","seq":15}` |
| `identify` | `id` | Flashes one stick | `{"t":"identify","id":"…c1f4","seq":16}` |
| `fire` | `id` | Runs one comet up one stick | `{"t":"fire","id":"…c1f4","seq":17}` |
| `sweep` | | Runs a comet across the line, stick by stick | `{"t":"sweep","seq":18}` |
| `cue` | `kind` | Plays a cue once on every stick, over the effect. `kind` is `run`, `wave`, `burst` or `pop`. The stick that gets it picks a start time 200 ms ahead on the shared clock and passes that on, so all sticks start together | `{"t":"cue","kind":"run","seq":19}` |
| `test` | `on`, `marks` | Show colors and dark bands. The optional list of IDs sorted by hardware ID keeps each mark stable while the user moves sticks. | `{"t":"test","on":true,"seq":33}` |
| `level` | `on`, `lines`, `pick` | Level lines: every stick of the group lights a thin line at each height in `lines` (up to four, millimetres above the floor) and is dark elsewhere. Each stick places them from its own `lights`, so sticks whose sizes are right show them level. `pick` is the id of the stick being moved: its lines are yellow, the others white. Renew every 2.5 s. It expires after 6.5 s to restore the scene if the phone disappears. | `{"t":"level","on":true,"lines":[400,1120],"pick":"…c1f4","seq":35}` |
| `sync-check` | `on` | Run a temporary comet on the group clock. Renew every 2.5 s. It expires after 6.5 s to restore the scene if the phone disappears. | `{"t":"sync-check","on":true,"seq":34}` |
| `recall` | `set`, `own` | Restore the base and overrides together on each stick. Key overrides by hardware ID. The group elects the microphone. | `{"t":"recall","set":{"on":true,"effect":"candle","color":"auto","brightness":0.35,"speed":1,"sync":true,"audio":false},"own":{},"seq":35}` |
| `rename` | `id`, `name` | Up to 20 characters. An empty name goes back to `"Stick <number>"` | `{"t":"rename","id":"…c1f4","name":"Tall one","seq":20}` |
| `slot` | `id`, `slot` | Gives a stick a number, 1 to 99. If another stick has it, the two swap, whatever group that one is in | `{"t":"slot","id":"…c1f4","slot":3,"seq":21}` |
| `order` | `order` | Sets the line-up order of the group: a list of its ids, left to right | `{"t":"order","order":["…c1f4","…c2aa"],"seq":22}` |
| `renumber` | | Numbers the group's sticks from 1, left to right, passing over numbers that sticks in other groups have | `{"t":"renumber","seq":23}` |
| `group` | `id`, `to`, `name` | Puts one stick, of any group, in another group. `to` is the id of a group that has sticks; the stick takes that group's name, scene, clock and line, and stands at the end of its line. Leave `to` out and give `name` (1 to 20 characters) to make a new group: the stick that gets the command makes the id, and the stick keeps showing what it showed. API 2 | `{"t":"group","id":"…c1f4","name":"Home","seq":29}` |
| `clock` | `zone`, `rule`, `now`, `wake`, `bed` | Sets the time zone and POSIX TZ rule on every stick that hears it. `now` is in milliseconds since 1970 and used only without internet time. For Living Day, set `wake` and `bed` as minutes past midnight, `"h:mm"` or `null` for the defaults. | `{"t":"clock","zone":"Europe/Berlin","rule":"CET-1CEST,M3.5.0,M10.5.0/3","now":1796003200123,"wake":"7:00","bed":"23:00","seq":30}` |
| `celebrate` | `color` | Asks Living Day for a celebration at this hour. The stick chooses the form and a group start time, then reports the form in an `event`. Color is optional. | `{"t":"celebrate","color":"#00c8b4","seq":36}` |
| `preview` | `minutes`, `rate` | Preview Living Day at another time on the receiving stick. Use `-1` for `minutes` to stop. | `{"t":"preview","minutes":1290,"rate":60,"seq":37}` |
| `group-name` | `name` | Renames the group, 1 to 20 characters. Its id stays. API 2 | `{"t":"group-name","name":"Living room","seq":30}` |
| `count` | `id`, `n` | Used while counting a stick's LEDs. The stick lights its first `n` LEDs dimly, with a green light on the last one, and LEDs past its saved count can light. `n: 0` ends it; it also ends 10 seconds after the last message. Nothing is saved: send `hardware` for that | `{"t":"count","id":"…c1f4","n":212,"seq":23}` |
| `hardware` | `id`, `leds`, `direction`, `lights` | LED count (1 to 1200), which end pixel 0 is at (`"up"` = bottom), and where the lights are: `lights` is `{ "first", "length" }` in whole millimetres (`first` -5000 to 5000, `length` 100 to 5000), or `null` for the usual of the build. Any of the three may be left out | `{"t":"hardware","id":"…c1f4","lights":{"first":352,"length":1190},"seq":24}` |
| `dmx` | `id`, `desk`, `mode`, `universe`, `address` | A lighting desk on one stick, or on every stick of the sender's group with `"id":"all"`. With `"id":"all"`, leave `address` out or send `0`: one address sent to all puts every stick on the same channels. `desk` is `"off"`, `"auto"` or `"desk"`; `mode` `"standard"` or `"extended"`; `universe` 1 to 63999 (Art-Net reaches only 1 to 32768); `address` the first channel, or `0` for the default for its number. Any may be left out; an address past the end of the universe for the mode is moved back. Look commands (`set` and the others) are taken but do not show on a stick in Desk mode. Firmware 0.9.13-dmx and later | `{"t":"dmx","id":"…c1f4","desk":"desk","mode":"standard","address":17,"seq":29}` |
| `restart` | `id` | Restarts one stick, or all with `"id":"all"` | `{"t":"restart","id":"all","seq":25}` |
| `reset` | `id`, `level` | `"settings"` clears the name and `own` values. `"wifi"` makes the stick forget the network and go back to setup | `{"t":"reset","id":"…c1f4","level":"settings","seq":26}` |
| `wifi` | `ssid`, `pass`, `use` | Every stick saves the network. Leave `pass` out to keep the password already saved for it. With `"use":true` every stick restarts and joins it; a stick that cannot join goes back to another saved network in range | `{"t":"wifi","ssid":"Home","pass":"…","use":false,"seq":27}` |
| `wifi-forget` | `ssid` | Every stick removes the network and its password. Sticks that were on it restart | `{"t":"wifi-forget","ssid":"Home","seq":28}` |
| `setnet` | `off`, `ssid`, `pass` | Makes the set's own network for when there is no router, and every stick saves it: the name `Sticks! Party` and a password the stick makes up, or the ones already saved. To choose them, send `ssid`, which must start `Sticks! `, and `pass`, 8 to 63 characters. On a router the sticks make it by themselves after a minute. With `"off":true` every stick forgets it. When none of its saved networks is in range, a stick that has it hosts it (stick 1 first; each higher number waits 6 s longer) or joins the stick that does. The host takes 7 others: 4 more sticks and 3 phones, so up to 5 sticks. From 0.9.14 | `{"t":"setnet","seq":29}` |
| `forget` | `id` | Drops a stick that is off from the list | `{"t":"forget","id":"…c2aa","seq":27}` |
| `adopt` | `ids` | Gives the Wi-Fi login to new sticks nearby: a list of ids, or `"all"` | `{"t":"adopt","ids":"all","seq":28}` |
| `show` | `song`, `pos`, `lead`, `stop` | Start or resync a score stored on the stick. Position and speaker delay are in milliseconds. Stop Live clears the song and pad overlays. | `{"t":"show","stop":true,"seq":31}` |
| `hit` | `fx`, `on` | Select an ID from `show.hits`. Tap effects fire once. For a hold send `on:true` every 250 ms and `on:false` on release. A hold times out after 600 ms without a refresh. The group shares a start clock. | `{"t":"hit","fx":"comet","seq":32}` |

Sliders send at most every 50 ms and always send the last value.

### Group settings and overrides

The firmware still accepts `recall` from other clients. The web app no longer sends it.
To apply settings together, send the complete group settings in `set`. The fields `on`, `effect`, `color`,
`brightness`, `speed`, `sync` and `audio` are required. Put each stick's overrides in `own`,
keyed by its full 12-digit ID. Use an empty object to clear all overrides. A stick left out
of `own` follows the group. The command validates the whole scene first. Each stick applies
the shared settings and its own overrides together.

### Songs and Live pads

The `show` object appears in `hello`, `GET /api/system` and `show` messages. Each entry in
`songs` has `id`, `title` and `durationMs`. The `set` identifies the type of score, `cue` or
`composer`. For a playing song, elapsed milliseconds at the sender are `clock - anchor`.
Add the time since the message arrived to estimate the position now.

To start or resync a score, send its ID and the current position in milliseconds. Use
`lead` for the speaker delay, from −2000 to 5000 ms. The stick rejects an unknown song.
The group uses `clock - pos + lead` as its start time. See [Songs](../firmware/parade/).

```json
{"t":"show","song":"test-a","pos":12040,"lead":180,"seq":38}
```

Read the available pad effects from `show.hits`. Each entry has an `id`, a `title` and
a `hold` flag. The app displays all eight pads in this order. These are
the [eight effects](../firmware/parade/#the-pads) in firmware order.

| Pad | `id` | `hold` | Position |
| --- | --- | --- | --- |
| Charge | `charge` | `true` | 1 |
| Fireworks | `fire` | `false` | 2 |
| Storm | `storm` | `true` | 3 |
| Comet | `comet` | `false` | 4 |
| Blackout | `black` | `true` | 5 |
| Sides | `sides` | `true` | 6 |
| Blinders | `blind` | `true` | 7 |
| Kick | `kick` | `false` | 8 |

A tap sends one `hit`. For a hold, send `"on":true` on press and every 250 ms, then
`"on":false` on release. A hold expires 600 ms after the last refresh. The stick sets the
start 60 ms ahead on the group clock, or 40 ms for Kick. Pads can overlap each other, a
song or the scene. Up to two Comets can overlap. Each climbs for 340 ms and glows for
another 650 ms. Stop Live sends `{"t":"show","stop":true,"seq":39}`.

Run, Wave, Burst and Pop remain available through the separate `cue` command and in
song scores. If an older controller offers them as pads, the app ignores those entries
and keeps supported assignments in place.

## Groups

Every stick is in exactly one group, for example *Living room* for one that stays there and
*Party* for the rest. Each group has its own scene, its own leader and its own clock: a
change in one group never shows on the sticks of another, and the sticks of a group stay in step
with each other, not with the rest. A stick still hears every stick on the network and lists them
all.

### Group id

- 1 to 8 characters, `a`–`z` and `0`–`9`. Made once, when the group is made: six random hex
  digits, such as `"3fa9c1"`. It stays the same when the group is renamed, when its leader
  is switched off or another stick leads, and when its sticks restart. Every stick of the group
  keeps it in flash.
- `"main"` is the group of a stick that was never put in another, with the name `"Sticks"`. A stick
  whose firmware has no groups (API 1) is counted in `"main"`, but it does not keep groups apart:
  it takes the newest scene it hears from any group. Groups need every stick on the network on
  API 2.
- The name is for people: up to 20 characters, and it can change. When two renames cross, the newer
  one wins.
- A group exists while at least one stick is in it. Other programs should use the id, not the name,
  to tell groups apart: Home Assistant treats one group id as one device, and Sticks! Composer plays
  a show to one group id.

### What a group shares, and what the network shares

| Shared by the sticks of one group | Shared by every stick on the network |
| --- | --- |
| The scene: effect, color, brightness, speed, on or off, sync, audio | The Wi-Fi and the saved networks |
| The clock, set by the group's leader: the online stick with the lowest number | Stick numbers (`slot`): no two sticks share one |
| The line-up order, and with it where each stick stands for effects that travel | `sticks.local` (see below) |
| The listening stick (the leader), its beats, cues and the sweep | Giving the Wi-Fi login to new sticks (`adopt`), `forget` |
| Line-up colors (`test`) | |

`sticks.local` is answered by one stick on the whole network: the online stick with the lowest
number, whatever its group. So the app can open from a stick in any group; it then connects to a
stick of the group the phone picked last (the app keeps that choice on the phone).

### Controlling a group

A program controls a group by talking to any stick in it, over the same WebSocket as the app.
Every stick of a group gives the same answers for it. To reach a group: find any stick (by
[mDNS](#finding-sticks), or `sticks.local`), read `sticks` in its state, and open
`ws://<ip>/ws` on an online stick whose `group` is that id. When that stick goes away, use another
stick of the group: the group id, its scene and its other sticks carry on. Send `group` with every
command, so a stick that has been moved to another group in the meantime refuses it.

Putting a stick in another group is one `group` command, sent to any stick. A stick that moves into
a group that has sticks takes their scene and clock within a few seconds, the same way a stick that
starts does. Moving the last stick out of a group ends that group.

### Lending a stick, and sending it back

The app lets a stick be moved into another group and sent back to the group it came from. A stick
remembers where it came from, so any phone can offer *Send back* (from 0.9.14):

- A [stick](#stick) gains `from`: `{ "id", "name" }`, the group it was in before it was moved into
  a group that had sticks, or `null`. It is kept over a restart, and sticks tell each other in
  the heartbeat (`fg`, `fn`). It is set by a `group` command with
  `to`, unless the stick already has one. It is cleared when the stick is moved back to that group,
  when it makes a new group (`name` without `to`), when the command carries `"stay": true` (the app
  sends this for the other sticks that start a new group together), and when a `group` command
  names the group the stick is already in.
- A group whose sticks are all in other groups has no stick to report it. The app lists it from the
  `from` of its sticks, and sends them back with `to` and `name`, so the group keeps its id and
  name. Its scene is not kept: the first stick back keeps showing what it showed.

The simulated sticks leave `from` out with `--no-from`, to test compatibility with older firmware.

## Finding sticks

Every stick on the Wi-Fi announces itself by mDNS (Bonjour) as a `_sticks._tcp` service on port 80,
under its own name, `sticks-xxxx`, where `xxxx` is the end of its id. The record keeps that name
when the stick starts or stops answering `sticks.local`. Its TXT entries:

| Key | Value |
| --- | --- |
| `mac` | The stick's `id`: its Wi-Fi address as 12 hex digits |
| `api` | The interface version, `2` |
| `fw` | Firmware version |
| `model` | `short` (up to 600 LEDs, such as a 5 ft stick with two reels) or `long` (more than 600, such as a 6 ft stick) |
| `group` | Its [group id](#group-id) |
| `gname` | Its group's name |
| `name` | The stick's name |
| `slot` | The stick's number |

A stick updates the record when any of these change (it is moved to another group, the group is
renamed, it is renamed or renumbered). On a Mac, `dns-sd -B _sticks._tcp` lists the sticks and
`dns-sd -L sticks-c1f4 _sticks._tcp` shows one record. A stick also announces `_http._tcp`.

The simulated sticks have no mDNS. They all share one address, so a phone or program names the
stick it means with `?s=<id>` on `/ws` and `/api/system`; without it the first stick answers. Start
them with `--group2 6` to put stick 6 in a second group, *Group 2*.

## HTTP

| Request | When | Answer |
| --- | --- | --- |
| `GET /api/system` | Any time | The whole state, as in [State](#state) |
| `POST /api/games` with body `{"url":"http://192.168.1.20/"}` | Any time | A Sticks! Games program says where its pages are, and says it again every 30 s. `{"ok":true}`. The stick redirects `GET /play` to `/games`, puts `games` (the address) in `/api/system` and `hello` and sends phones `{"t":"games","url":…}`. The Games tab then uses that host. Forgotten 90 s after it was last said, or at once with `{"url":""}`. Only `http://` addresses under 96 characters. From 0.9.22 |
| `GET /play` | Any time | A redirect to `/games` while a computer is hosting. Otherwise a short "No games right now" page. Open `/games` directly to play on the sticks when there is no computer host. From 0.9.22 |
| `GET /api/wifi/scan` | Any time | Networks in range: `{"networks":[{"ssid":"Sticks","rssi":-52,"lock":true}]}`. `lock` is `true` if the network needs a password |
| `POST /api/wifi` with body `{"ssid":"Sticks","pass":"…"}` | Setup mode | Leave `pass` out to use the password saved for that network. The stick tries to join, which can take up to 15 seconds. `{"ok":true,"ssid":"Sticks","address":"http://sticks.local"}`, and it restarts onto that network. Or `{"ok":false,"error":"wrongPassword"}` |
| `POST http://<stick ip>/api/ota?sig=<signature>&v=<version>` with the firmware file as the raw body | Any time | Installs a firmware file sent from the phone. `sig` is the release's signature, as in the feed (base64, URL-encoded). `{"ok":true,"bytes":1264576}`, and the stick restarts into the new firmware, on trial (see [Firmware updates](#firmware-updates)). Without `sig`, a released build answers status 403 and `{"ok":false,"error":"unsigned"}`, except in the first two minutes after it was plugged in; a build made on a computer takes the file. On failure, status 500 and `{"ok":false,"error":…}`: `badSignature`, `badHash` or `updateFailed` |
| `GET http://<stick ip>/api/update` | Any time | What this stick knows about updates. See [Firmware updates](#firmware-updates). From 0.9.30 |
| `POST http://<stick ip>/api/update` with body `{"action":"check"}`, `{"action":"install"}` or `{"channel":"beta"}` | Any time | Looks at sticks.party now, installs the newest version it found, or changes the channel (`"stable"` or `"beta"`). The answer is the same object as `GET`, with `ok`, and `error` when refused: `busy`, `noUpdate` or `badRequest`. From 0.9.30 |
| `GET http://<stick ip>/api/fleet` | Any time | This stick's logbook and whether it checks in with sticks.party. See [The logbook and check-ins](#the-logbook-and-check-ins). From 0.9.45 |
| `POST http://<stick ip>/api/fleet` with body `{"share":true}`, `{"share":false}` or `{"action":"checkin"}` | Any time | Switches check-ins on or off (kept on the stick; off until someone switches it on), or checks in now. The answer is the same object as `GET`, with `ok`, and `error` when refused: `off` (check-ins are off), `offline` (not on a router) or `badRequest`. From 0.9.45 |
| `GET http://<stick ip>/api/link` | Any time | Whether this stick is linked to an account. See [Linking a stick to an account](#linking-a-stick-to-an-account). From 0.9.45 |
| `POST http://<stick ip>/api/link` with body `{"action":"show"}`, `{"action":"answer","code":"052"}` or `{"action":"stop"}` | Any time | Shows three colors on the stick, and trades the right answer for a ticket. The answer can let a phone in for [control from afar](#control-from-afar). From 0.9.45 |
| `GET http://<stick ip>/api/far`, `DELETE http://<stick ip>/api/far/<phone id>` | Any time | The phones that control this stick from afar, and forgetting one. See [Control from afar](#control-from-afar). From 0.9.45 |
| `POST http://<stick ip>/api/songs` with a song file as the raw body | Any time | Stores songs on the stick, where they stay through firmware updates. The file is made by `firmware/tools/parade_bake.py --blob`; [`firmware/tools/songs_send.py`](../firmware/tools/songs_send.py) makes and sends it. `{"ok":true,"bytes":…}`, and the stick restarts with the new songs. A damaged, cut or too-big file is refused with status 400 and the old songs stay. Status 409 and `"playing"` or `"updating"` while a song plays or an update runs. From 0.9.34 |
| `DELETE http://<stick ip>/api/songs` | Any time | Removes the stored songs; the stick restarts. Refused like `POST`. From 0.9.34 |
| `GET http://<stick ip>/api/fx` | Any time | The personal effects this stick has: `{"ok":true,"effects":[{"id":"x-…","crc":"…"}]}`. Firmware without them answers with the web page instead of JSON. From 0.9.52 |
| `POST http://<stick ip>/api/fx` with one effect file as the raw body | Any time | Saves a personal effect (`firmware/src/fxvm.h`). It can be chosen by its id at once and stays through updates. Answers like `GET`, or status 400 with `ok: false` and `error`. At most 12. From 0.9.52 |
| `DELETE http://<stick ip>/api/fx` | Any time | Takes the personal effects off the stick. What showed one goes back to Rainbow. From 0.9.52 |
| `POST /api/setnet` with body `{}` | Setup mode | A name and password for the set's own network, made up by the stick and not saved yet: `{"ok":true,"ssid":"Sticks! Party","pass":"mangodisco42"}`. The phone shows them before the setup network goes away |
| `POST /api/setnet` with body `{"ssid":"Sticks! Party","pass":"mangodisco42","start":true}` | Setup mode | Saves the set's network, makes the stick number 1 if it has no number, and restarts it hosting that network. `{"ok":true,"ssid":"…","address":"http://sticks.local"}`. The name must start `Sticks! ` (`Sticks-Set-`, the older form, still works), the password must be 8 to 63 characters, otherwise `badRequest`. Outside setup mode: `notInSetup` |
| `GET` anything else | Any time | The app's files. An unknown path returns the app's first page |

Values of `error` from `POST /api/wifi`:

| `error` | Meaning |
| --- | --- |
| `wrongPassword` | The network refused the password |
| `notFound` | No network with that name is in range |
| `noAnswer` | The network did not answer in time |
| `badRequest` | The request body was not understood |

### Who a stick answers

A stick answers its own app, the iPhone app, and pages and programs on the same network. A page
from anywhere else gets `403` with `{"ok":false,"error":"origin"}` from the API, and its WebSocket
is closed without a message.

- A request with no `Origin` header is answered. Programs that are not browsers send none.
- An `Origin` is accepted when it is the stick's own page (same name as `Host`, over `http`), a
  private network address, a `.local` name, `localhost`, or `sticks://app` (the iPhone app).
- On a router, `Host` has to be an address or a `.local` name. On the setup network and on the
  sticks' own network any name is accepted, because phones ask for other names there.
- An accepted `Origin` is sent back in `Access-Control-Allow-Origin`, so one stick's app can update
  the other sticks, and a games program on the network can announce itself.

The rule is in `firmware/src/origin.h`, with its test in `firmware/test/origin`.

## Firmware updates

What happens, in plain words, is on the [Updates](updates.md) page. This is what a program sees.

A stick schedules a check of `http://sticks.party/firmware/<channel>.json` five seconds after
it joins or rejoins a router. A successful check schedules the next one in 12 hours. Failed
attempts retry after 30 seconds, two minutes, ten minutes and then hourly. A fresh connection
starts the sequence again. The stick skips scheduled checks during setup or on the sticks'
own Wi-Fi. Checking never installs a build.

This example shows the feed for an earlier stable release.

```json
{ "version": "0.9.37", "date": "2026-12-15", "channel": "stable",
  "bin": "https://sticks.party/firmware/sticks-0.9.37.bin",
  "size": 1264576, "sha256": "…", "sig": "…", "notes": ["One-tap firmware updates from the app"] }
```

`sig` is an ECDSA P-256 signature of the file's SHA-256, base64. The stick downloads over
plain `http` and verifies the build against the key in
[`firmware/src/fwkey.h`](../firmware/src/fwkey.h) before switching. See `/api/ota` above for the
rules for uploading a file by hand.

`GET /api/update` on a stick answers:

| Name | Type | Meaning |
| --- | --- | --- |
| `fw` | string | The version this stick runs |
| `channel` | string | `"stable"` or `"beta"`. Kept on the stick |
| `state` | string | `idle`, `checking`, `downloading`, `installing`, `done` or `failed` |
| `pct` | number | How far a download is, 0 to 100 |
| `error` | string | Why the last check or install failed, or empty |
| `checked` | boolean | A feed check has succeeded for this router connection and channel. A new connection or channel clears this flag. |
| `available` | boolean | `true` when `latest` is newer than `fw` |
| `latest` | object or null | The latest result, with `version`, `date`, `size` and up to four release notes in `notes` |
| `rolledBack` | string | The version this stick went back from by itself, or empty. A new version starts on trial: if it does not stay up for a minute, three starts in a row, the stick returns to the one before |
| `release` | boolean | `true` for a published build, `false` for one made on a computer |
| `sigCheck` | boolean | The signature check passed its own test at start-up |
| `songs` | number | How many songs this stick has |
| `songsStored` | boolean | `true` when those songs are in the stick's own storage, so an update keeps them |

### Updating from the app

- When opened, the app checks online sticks across groups through `GET /api/update`. It checks
  again when sticks return or the app comes back into view. The app can refresh the feed using
  `POST /api/update` with `{"action":"check"}`.
- The app offers an update for eligible sticks on the current channel. A newer version must
  be available from the stick's feed or as a signed file on the phone. The app skips sticks
  whose song storage it cannot verify. With `songs > 0` and `songsStored: false`, the songs
  are part of the old firmware. Store them first with `/api/songs` so the update keeps them.
- Installation starts when someone confirms the list in the app. The phone sends
  `{"action":"install"}` to one stick at a time or sends the saved file with its signature to
  `/api/ota`. It follows
  `state` and `pct` and checks the version when the stick comes back. An offline stick can be
  updated after it rejoins.
- A file picked by hand goes to `/api/ota`. The app reads the version from the ESP-IDF app
  descriptor or file name and adds it as `v`.

## The logbook and check-ins

From 0.9.45. What it is for, in plain words, is in [`fleet/`](../fleet/).

**The logbook** is always kept. Each stick counts the seconds it has been powered, the seconds it
has shown light and what kind of light, and how it started each time. It is stored on the stick
(soon after each start, then every five minutes while it changes, every thirty during a song or a
game) and survives restarts and updates. It holds nothing about people or places. It is the `log`
object in `/api/system` and in `GET /api/fleet`.

From 0.9.52 the logbook also says how hard the LEDs worked. Four times a second the stick looks at
what it is sending the strip and adds it up, over its whole life:

- `full`: red, green and blue, each in seconds at full brightness. A second at a quarter of full
  counts as a quarter of a second.
- `zones`: the same for eight equal parts of the strip, the bottom one first, all colors together.
- `levels`: seconds lit by the current the LEDs drew, as a share of the most the stick's supply
  allows: under 10%, 10 to 25%, 25 to 50%, 50 to 75%, and above. The current is worked out from the
  colors sent, not measured.

They start at zero with the update that brings them, so on an older stick `levels` adds up to less
than `lit`.

**Check-ins** are off until someone switches them on with `POST /api/fleet {"share":true}`. A
stick that shares sends one `POST http://sticks.party/fleet/checkin` 30 seconds after it joins a
router and then every half hour or so (the server's answer says when, between 10 minutes and a day;
hourly if it does not say).
Misses are tried again after 1, 5 and 30 minutes, then hourly. A check-in waits while a song, a
game, a lighting desk, live frames or an update is running, while less than 58 KB of memory is
free, and on the sticks' own Wi-Fi.

The body is everything a check-in says. There is no name, no network name, no address and
nothing anyone typed:

```json
{ "v": 1, "id": "a0b76530c1f4", "seq": 7, "fw": "0.9.42", "slot": 3, "group": "main", "leds": 597,
  "channel": "stable", "release": true, "up": 3605, "rssi": -58, "heap": 81064, "heapMin": 45428,
  "log": { "on": 90000, "lit": 40000, "fx": 30000, "song": 8000, "game": 1500, "desk": 500,
           "starts": { "power": 12, "restart": 4, "crash": 1, "brownout": 0, "other": 0 }, "last": "power",
           "full": [900, 400, 1300], "zones": [700, 800, 900, 900, 900, 900, 800, 700],
           "levels": [2000, 500, 200, 50, 10] } }
```

`rolledBack` is added when the stick went back from a version by itself. `seq` goes up by one
with every check-in.

The sticks have no TLS, so a check-in travels as plain `http`, like the update feed: anyone on
the way can read it, which is why nothing personal is in one. Nobody can fake one or send an old
one again:

- Each stick makes its own ECDSA P-256 key pair the first time it checks in. The private key
  stays on the stick. `X-Sticks-Key` carries the public key (base64 of x and y, 64 bytes) and
  `X-Sticks-Sig` the signature of the body's SHA-256 (base64 of r and s, 64 bytes).
- The server remembers the first key it sees for a stick and refuses any other (status 403).
- The server refuses a `seq` it has already had (status 409, with the `seq` it has reached, which
  the stick then counts on from).

The server answers `{"ok":true,"next":3600}`, with `"linked":true` for a stick that is linked to an
account. When the stick may not report (its owner chose not to share, or unlinked it) the answer is
`{"ok":true,"linked":…,"share":false,"next":86400}`: nothing of the check-in is kept, and the stick
stops sending them. It notes the town the connection comes from, as
Cloudflare reports it, and does not keep the address.

`GET /api/fleet` on a stick answers:

| Name | Type | Meaning |
| --- | --- | --- |
| `share` | boolean | Check-ins are switched on |
| `linked` | boolean | The stick is linked to an account, as it last heard. From 0.9.45 |
| `state` | string | `idle` or `checking` |
| `last` | object or null | The last check-in since this start: `ok`, `error` (`noInternet`, `refused`, `otherKey`, `again`, `noKey`, `tooLong` or empty) `ago` in seconds, and `stack`, the bytes of stack its task had to spare |
| `key` | string | This stick's public key, as sent in `X-Sticks-Key`, or empty before its first check-in |
| `seq` | number | The number of its latest check-in |
| `log` | object | The logbook, as in `/api/system` |

## Linking a stick to an account

From 0.9.45. A person links a stick to their Sticks! account by showing that they can see it. The
stick learns nothing about the account, only that it is linked and whether it may report.

1. The app sends `{"action":"show"}`. The stick shows three of six colors for 60 seconds, as three
   equal parts, never one color twice side by side. The answer has `seconds`.
2. The app asks for the top, the middle and the bottom one, and sends them as three digits, the
   bottom one first: `{"action":"answer","code":"052"}`. The digits are 0 red, 1 yellow, 2 green, 3 blue, 4 pink,
   5 white. There is one try. The right answer brings `{"ok":true,"ticket":"L1.…"}`.
3. The app opens `https://sticks.party/link/#t=<ticket>`, with several tickets separated by commas.
   What follows `#` stays in the browser. The page says what a linked stick
   reports, signs the person in, and sends the tickets to the server ([`fleet/`](../fleet/)).
4. The stick asks the server a few times over the next two hours whether it was linked.

`{"action":"stop"}` puts the colors away. Values of `error` from `POST /api/link`:

| `error` | Meaning |
| --- | --- |
| `busy` | A song, a game, a lighting desk, live frames or an update is running |
| `wrongColors` | Not the colors it showed. With `seconds`, how long until it shows new ones; without, it shows them when asked |
| `locked` | Too soon after a wrong answer, with `seconds`. The first two misses in a row cost no wait; the third costs 30 seconds, and each one after it twice as long, up to a day |
| `noColors` | It is not showing any: the minute is over, or this was the second answer |
| `failed` | It could not make a ticket |
| `badRequest` | The request body was not understood |

`GET /api/link` answers `linked`, `share` and `showing` (booleans), with `seconds` while the colors
show and `locked` (seconds) while it waits.

**A ticket** is `L1.<chip id>.<ticket number>.<stick number>.<time>.<key>.<signature>`. The time is
in unix seconds, or 0 when the stick does not know it. The key is the one the stick signs its
check-ins with, and the signature covers everything before its dot; both are base64url. Each ticket
links a stick once, and is good for an hour when it has a time.

**The stick's question** is `POST http://sticks.party/fleet/linked` with the body
`{"v":1,"id":"a0b76530c1f4","ask":"linked"}`, signed like a check-in. The answer is
`{"ok":true,"linked":true,"share":false,"next":86400,"owner":"9f2c41d07be5a386","ticket":12}`. `owner`
stands for the person: it says nothing about them, is another one on every stick, and changes when the
stick is linked to somebody else. `ticket` is the number of the last ticket that linked the stick. The
answer to a linked stick's check-in has both too. A stick asks after it handed out a ticket, and once a
day while the server says `share` is false. The pages always link with it true. Switching check-ins off
by hand (`POST /api/fleet {"share":false}`) stops the question too, until the stick is linked again.

## Control from afar

From 0.9.45. What it is for, in plain words, is in [`far/`](../far/).

A stick that has let at least one phone in keeps one WebSocket open to the relay at
`ws://sticks.party/far/stick?id=<stick id>` (plain http, port 80). A phone opens
`wss://sticks.party/far/app?stick=<stick id>`. The relay passes sealed frames between the two.
What a phone sends inside them is what it sends on the stick's own WebSocket at home.

### Keys and formats

Everything is P-256. A public key is 64 raw bytes, x then y. A signature is 64 raw bytes, r then
s, ECDSA over SHA-256 of the text given below as UTF-8. In JSON both are base64 with padding (88
characters).

A phone has two key pairs: one signs, one is for key agreement. So does a stick. A phone's short
name, `pid`, is the first 8 bytes of SHA-256 of its signing public key, as 16 hex digits.

The secret a stick and a phone share is the x coordinate (32 bytes) of ECDH between the stick's
agreement key and the phone's agreement key.

### Letting a phone in, at home

A phone is let in with the answer to the linking colors
([Linking a stick to an account](#linking-a-stick-to-an-account)), from the same network. The answer
carries the phone's public keys and the reply the stick's:

```json
{"action":"answer","code":"052","far":{"sign":"<key>","agree":"<key>","label":"iPhone"}}
{"ok":true,"ticket":"L1.…","far":{"id":"a0b76530c1f4","sign":"<key>","agree":"<key>","phone":"<pid>"}}
```

`label` is up to 24 bytes and is only shown to people. When the phone could not be let in, the reply's
`far` is `{"error":…}`: `badKey`, `full` (8 phones) or `failed`. The ticket is good all the same. A
reply with no `far` comes from firmware without control from afar.

| Request | Answer |
| --- | --- |
| `GET /api/far` | `{"line":"off"|"waiting"|"connecting"|"proving"|"on","why":…,"up":seconds,"listening":n,"sign":<key>,"agree":<key>,"phones":[{"id":<pid>,"label":…,"when":unix seconds}]}` |
| `DELETE /api/far/<pid>` | `{"ok":true}`: the stick forgets that phone and its line to the stick closes. |

A phone works from afar once the ticket it came with has linked the stick. Until then the stick keeps it
aside, in memory only (`GET /api/far` says `"aside":true`), and it can do nothing. The stick asks the
accounts server ten seconds after giving out a ticket, and again less and less often. `POST /api/link`
with `{"action":"linked"}` has it ask at once, at most every three seconds; the reply is
`{"ok":true,"in":["<pid>"],"aside":true}`, with the phones let in so far. A stick that restarts forgets
the phone it kept aside, and its colors have to be tapped again. A ticket nobody used, or one refused
because the stick is somebody else's, lets no phone in. The accounts server never sees a phone's keys.
The stick forgets phones by what that server says of the link:

- Unlinked: every phone, as soon as the stick hears of it.
- Linked to somebody else (`owner` in the answer changed): every phone let in before the latest ticket.

It hears of either with its next check-in, about half an hour at most while it is on a router.

It is one stick at a time. A stick never passes a phone on to the other sticks of its group: what
sticks tell each other is not signed, so a stick cannot vouch for a phone. A phone uses the same two
key pairs with every stick, so its `pid` is the same on all of them. A command for the group still
reaches every stick in it through the one with a line.

### The relay

Text messages, one JSON object each, at most 24,576 characters.

1. The relay opens with `{"t":"who","n":<16 random bytes, base64>}`.
2. A stick answers `{"t":"me","key":<its signing key>,"sig":…,"phones":[<signing key>, …]}`,
   signing `"sticks-far stick v1\n<stick id>\n<n>"`. At most 8 phones.
   A phone answers `{"t":"me","key":<its signing key>,"sig":…}`, signing
   `"sticks-far phone v1\n<stick id>\n<n>"`.
3. The relay answers `{"t":"ok"}` or closes the line.

After that:

| From | Message | Meaning |
| --- | --- | --- |
| relay to stick | `{"t":"open","p":<pid>}` | that phone has a line now |
| relay to stick | `{"t":"from","p":<pid>,"m":<frame, base64>}` | a frame from it |
| relay to stick | `{"t":"shut","p":<pid>}` | it left |
| stick to relay | `{"t":"to","p":<pid>,"m":<frame, base64>}` | a frame for it |
| stick to relay | `{"t":"phones","phones":[…]}` | the list changed; a phone no longer on it loses its line |
| phone to relay, relay to phone | `{"t":"m","m":<frame, base64>}` | a frame |

A phone that asks for a stick with no proved line gets `404 {"ok":false,"error":"offline"}`
instead of a WebSocket. One phone has one line to a stick: a second line with the same key
replaces the first.

Close codes: `4401` bad signature, `4403` not this stick's key, or a phone the stick does not
name, `4408` no proof within 15 seconds, `4409` replaced by a newer line, `4410` the stick's line
went away, `1007` not understood, `1009` too long.

A stick with no phone left keeps no line. So the last phone a stick forgets sees the stick's line
go away (`4410`, then `offline`), not `4403`. `4403` reaches a forgotten phone only while another
phone keeps the stick's line up.

`POST https://sticks.party/far/presence` with
`{"key":<phone signing key>,"at":<unix seconds>,"ids":[<stick id>, …],"sig":…}`, signing
`"sticks-far presence v1\n<at>\n<ids joined by commas>"`, answers `{"ok":true,"on":[<stick id>, …]}`:
the sticks among those (at most 32) that have a line open and name this phone. `at` may be off by
two minutes. Errors: `400 bad`, `401 clock`, `401 sig`.

### Frames

A frame is binary. Its first byte says what it is.

| Frame | Sent by | When |
| --- | --- | --- |
| `01`, then 16 random bytes `Ns` | stick | on `open` |
| `02`, then 16 random bytes `Np` | phone | on receiving `01`; once per line |
| `03`, then `n` (4 bytes, big-endian), ciphertext, tag (16 bytes) | either | after that |

The two keys of a session are HKDF-SHA256 with the shared secret as input key, `Ns` then `Np`
(32 bytes) as salt, and as info the ASCII text `sticks-far v1 phone to stick` or
`sticks-far v1 stick to phone`, 32 bytes out each.

A sealed frame is AES-256-GCM: the nonce is 8 zero bytes then `n`, the additional data is the
frame's first 5 bytes. `n` counts up from 1 in each direction. A frame whose `n` is not above the
last one taken is dropped, and so is one that does not open. A new line starts a new session.

The longest text a stick seals is 16,384 bytes; the longest it takes from a phone, about 3,400.

### Inside the frames

JSON, as on the stick's own WebSocket.

A phone starts with `{"t":"hello","c":<its client id>}`. The stick answers
`{"t":"hello","far":true,"system":{"api":…,"self":…,"scene":{…},"sticks":[…],"group":{…},"groups":[…],"playing":bool}}`,
the part of the state the Effects screen shows, or `{"t":"busy"}` when its memory is short: ask
again in a few seconds. The phone may ask again at any time.

Commands a stick takes from afar: `set`, `global`, `match`, `useGroup`, `recall`, and `show` with
`"stop":true` and no `song`. A command with a `seq` is answered `{"t":"ack","seq":n}` or
`{"t":"nack","seq":n}`. Any other command is answered `{"t":"nack","seq":n,"why":"home"}`.

While a phone has a session the stick tells it `{"t":"scene","scene":{…}}` and
`{"t":"sticks","sticks":[…],"group":{…},"groups":[…]}` when they change, whoever changed them,
at most four times a second for the scene and once in three seconds for the sticks. These carry
no `by`, `seq` or `clear`: each one is the state as it stands, and `scene.rev` orders them.

Two things a phone at home gets and a phone afar does not. The stick sends no `ping` afar: the
phone checks the line itself. And `playing` comes only in `hello`, so a phone that stops a song
asks `hello` again to see that it stopped.

## Games on the sticks

The stick that answers at `sticks.local` runs the game itself, on a router's Wi-Fi or on the
sticks' own (`firmware/src/gamehost.h`; Puff, Stick the Landing, Up and Over, Baton and Bonfire). How to play is on the
[Games](games.md) page. The app's Games tab speaks to the stick inside the app's own connection:

- phone to stick: `{"t":"game","m":{...}}`, where `m` is `hello`, `me`, `sit`, `stand`, `mode`,
  `start`, `tut`, `tutend`, `tap`, `leave`, `seen`, `mini`, `ping`, or `pick` (`stick`: the index, in the
  state's `layout`, of the stick a player wants to play on; any stick that is on)
- stick to phone: `{"t":"game","m":{...}}`, where `m` is `welcome` (with the list of games),
  `state`, `boards`, `cue`, `note`, `pong`, or `mini` (`h`: 48 cells of r, g, b as hex, the small
  live picture of a tutorial's stick)
- a stick that is not the host answers `{"t":"game","m":{"t":"host","ip":"..."}}`, and the app
  opens a connection to that stick for the game

Unless a player picks a stick, a game uses the group with the most sticks on. The host sends each
stick that has a part its "lane" fifty times a second: a
48-byte UDP packet to port 4879 that starts `SKG1` (`gamecore::encode`). A lane says what that
stick shows now (a player's light, puffs and window, a score, a fill) and each stick draws its own
picture from it, so nothing as large as a frame crosses the Wi-Fi. A stick that hears no lane for
0.6 s goes back to its scene. While it draws lanes a stick reports `stream: true`, as with live
frames. The house record is kept on the host stick. `firmware/test/games/run.sh` checks the rules
against the program's JavaScript tick by tick, and the room with pretend phones.

## Live frames

Firmware 0.9.1 and later. Run on three sticks at 50 frames a second, on a router and with no
router (see [Light shows from a computer](light-shows.md)). Frames of more than 487 pixels, sent in
parts, have not been run on a board.

A computer on the same Wi-Fi can send a stick its whole strip, frame by frame, for example a light
show worked out for a song. Each stick is sent its own frames, to its own address.

- UDP, to `<stick ip>` port 4878. Nothing is sent back.
- A frame of up to 487 pixels is one packet:

| Bytes | Contents |
| --- | --- |
| 0 to 3 | `SKF1` in ASCII |
| 4 and 5 | Sequence number, 0 to 65535, high byte first. Goes up by one each frame and wraps to 0 |
| 6 | Flags. Bit 0 set: this is the last frame, go back to the scene now. Other bits 0 |
| 7 | 0 |
| 8 and 9 | Number of pixels N, high byte first |
| 10 onwards | N × 3 bytes: red, green, blue for each pixel. Pixel 0 is the floor end of the stick |

- The values are sent to the LEDs as they are: the sender does the gamma. The stick turns the frame
  round itself when its `direction` is `"down"`, so pixel 0 is always the bottom.
- If N is not the stick's LED count, the first pixels are shown and any left over on the strip are
  dark.
- A packet with the wrong first four bytes, or whose length is not 10 + N × 3, is ignored.
- A frame whose sequence number is not newer than the last one taken is ignored. A difference of
  more than 32768 counts as older, so the numbers can wrap. After 500 ms without a frame any number
  is taken, so a sender can start again from 0.
- A frame is shown as soon as the stick has finished sending the one before to the strip. Of several
  waiting, only the newest is shown.
- While frames arrive the stick shows them instead of its effect, color and brightness. The power
  supply limit still dims a frame that would draw too much: with the 2600 mA limit of a short stick and 600
  LEDs, about 1880 mA is left for light: roughly 31 LEDs at full white, so bright frames come out
  dimmer than sent.
  The Boot button, a firmware update and counting the LEDs still show over the frames.
- 1500 ms after the last frame, or at once on the last-frame flag (that frame is not shown), the
  stick goes back to what it showed before. Nothing is saved and the scene is not changed.
- A packet must fit in one Wi-Fi packet (1472 bytes). A stick does not put together a packet that
  the network split.

A frame of more than 487 pixels is sent in parts, each its own packet. Firmware 0.9.4 and later.
Tested on a computer, not yet run on a board.

| Bytes | Contents |
| --- | --- |
| 0 to 3 | `SKF2` in ASCII |
| 4 and 5 | Sequence number of the frame. All parts of one frame carry the same number |
| 6 | Flags, as above |
| 7 | 0 |
| 8 and 9 | Number of pixels in the whole frame, high byte first. At most 1200 |
| 10 and 11 | Index of the first pixel in this part, high byte first |
| 12 onwards | The part's pixels, 3 bytes each. At most 486 pixels |

- The frame is shown when every pixel has arrived. The parts may come in any order, and at most 8.
- A part of a newer frame replaces a frame that is not whole yet. Late parts of the older one are
  ignored.
- To end the stream, send one part with the last-frame flag; it may carry no pixels.
- A stick takes both kinds of packet, whatever its length.
- Sending 1,018 pixels to the strip takes about 31 ms, so a long stick shows at most about 32
  frames a second; of the frames that arrive in between, the newest is shown.

### An even pace

Not in a released firmware yet. Over a busy Wi-Fi some frames come late, and then two or three at
once. A sender can ask the stick to hold each frame and show it at the pace it was sent:

- Look for `stream.hold` in `/api/system`: the longest hold in ms (280). Without it the stick shows
  frames as they come, and ignores the two fields below.
- Bits 1 to 3 of byte 6 (flags): the hold, in steps of 40 ms. 0 shows a frame as it comes.
- Byte 7: the sender's clock when it sent the frame, in steps of 4 ms, the low 8 bits. The same
  in all parts of a frame.

The stick shows a frame at the time it was sent, plus the quickest trip over the Wi-Fi seen lately,
plus the hold. So the sender draws each frame that much ahead of the music, and asks for the same
hold on every stick of the show; if one stick does not have `stream.hold`, on none. Up to 8 frames
wait, in 16 kB: five on a stick of 1,018 LEDs. A frame lost on the way stays lost.

`stream.late` counts frames that came after their time, `stream.skipped` held frames never shown,
and `stream.worst` is how far the latest one was behind the quickest trip, in ms: a hold of that
length would have caught them all. `stream.away` is the longest the stick's main loop went without
looking for frames, in ms, and `stream.stalls` how often that was 40 ms or more: high numbers mean
the stick was held up, low ones with many `dropped` mean the Wi-Fi delivered in bunches. `stream.held` says which parts of the loop took the time in those
slow passes, in ms.

`supply` in [State](#top-level) is the stick's power supply limit in mA (0.9.4 and later), so a
sender can work out how bright a frame may be. `stream.max` is the longest frame the stick takes.

A stick in Desk mode does not show frames, though its `stream` flag still reads `true`. Send
frames to each stick's own address; broadcast also arrives, but floods the Wi-Fi.

`stream` in [State](#top-level):

| Name | Meaning |
| --- | --- |
| `on` | `true` while frames are shown |
| `frames` | Frames taken since this stream started |
| `dropped` | Frames not shown since this stream started: older sequence number, or replaced by a newer one before the strip was sent |
| `bad` | Packets ignored for their first four bytes or their length since this stream started |
| `seq` | Sequence number of the last frame taken |
| `ago` | Milliseconds since the last frame was taken. `0` if none ever came |
| `max` | The most pixels the stick takes in one frame (1200) |

`firmware/tools/send_test_frames.py <stick ip>` sends a moving test pattern, for trying this
without the desktop tool.

### What the phone app does during a show

The app reads one field: `stream` on each entry of `sticks`. A show is playing while any stick in
the list has `"stream": true`. The top-level `stream` block is not used by the app.

- A phone is told as soon as the flag changes. The firmware sends the `sticks` message when this
  stick starts or stops showing frames, and when a heartbeat from another stick says that one
  started or stopped (at most four times a second). A phone that connects gets it in `hello`.
  The simulated sticks send `sticks` the same way. They may also send a `stick` message whose
  `patch` holds `stream`.
- The app shows a notice at the top of every tab: "A show is playing", and that the sticks are busy
  with a light show from Sticks! Composer. When only some sticks stream it adds "on 4 of 6 sticks":
  the number streaming, out of the sticks that are online.
- The controls that change what the sticks show are disabled, and the app does not send the
  commands that make those changes: `set`, `global`, `match`, `useGroup`, `identify`, `fire`,
  `sweep`, `cue`, `test` and `count`, and `hardware`. Commands for names, numbers, order, Wi-Fi,
  restart, reset and removing a stick are still sent. The app does not start a firmware update
  while a show plays: the update buttons are disabled and a line says to stop the show first.
- Each streaming stick shows "In the show" in the list, in place of its signal.
- When no stick streams any more the notice goes and the controls work again, with the scene that
  the sticks went back to. The scene itself is not touched by the show, so changes made from
  another phone during it are shown when it ends.

## Lighting desks

A lighting desk on the Wi-Fi can drive the sticks with Art-Net or sACN (E1.31), as fixtures. Each
stick reads its channels from its own start address and plays one of its own effects with the
desk's colour, brightness, strobe and rate. Firmware 0.9.13-dmx and later.

### Desk mode

Each stick stores a desk setting, set from the app (the `dmx` command):

| Setting | What the stick does |
| --- | --- |
| `off` | Ignores desks. The default |
| `auto` | A desk takes over while it sends. 3 s after the last sACN packet, or 10 s after the last Art-Net packet, the stick shows the app's scene again. An sACN packet that ends the stream hands it back at once |
| `desk` | The stick belongs to the desk. It is dark until the first packet. When the signal goes (the same 3 s and 10 s, or an sACN stream end), it holds the last look for ever, with the strobe stopped, until new data arrives |

A stick leaves Desk mode only when the app sets it to `off` or `auto`. In Desk mode:

- The app's scene, `own` values, cues, comets and live frames do not show on it. Identify, line-up
  colours, counting the LEDs, the Boot button and firmware updates still do.
- The Wi-Fi status patterns do not show. A stick that loses the Wi-Fi mid-show holds its look.
- The desk's dimmer is followed at once, with no smoothing.

Art-Net waits longer than sACN because an Art-Net desk may send only when a value changes: QLC+
then repeats the universe every 2 s.

### Network

- Art-Net comes in on UDP 6454, sACN on UDP 5568. A stick takes sACN sent to its own address and
  to the multicast group of its universe (`239.255.<universe high byte>.<low byte>`). Sending to
  each stick's own address is steadier on Wi-Fi; multicast floods the network when no router on it
  answers IGMP.
- Universes are counted from 1, as sACN counts them. Art-Net counts from 0, so Art-Net
  universe 0 (net 0, sub-net 0, universe 0) is universe 1 here. QLC+ numbers them this way too.
- The start address is (number − 1) × 16 + 1 by default: sticks 1 to 8 sit at 1, 17, 33 … 113 on
  universe 1, and both modes fit. Sticks 33 and up start again from 1.
- A stick that is not `off` answers ArtPoll, so desks that list Art-Net nodes show
  it by name, with its mode, address and state. Its failsafe is reported as hold.
- With more than one desk on sACN, the higher priority wins until it has been quiet for 3 s. Art-Net
  has no priority: the newest packet wins.
- With no router, Art-Net and sACN reach the sticks the same way when a stick hosts the set's
  own Wi-Fi; the desk joins that Wi-Fi like a phone. See [DMX from a lighting desk](dmx.md).
- RDM, sACN synchronisation and pixel-by-pixel control (a later mode) are not supported.

### Fixture modes

Two modes, published as fixture files in [`fixtures/`](../fixtures/) (GDTF for grandMA3 and other
GDTF desks, grandMA2 through MA's GDTF converter, Open Fixture Library, QLC+). A published mode
never changes; new behaviour comes as a new mode. Every channel and every effect value, with
whether it uses the desk's colour and how long it loops, is in
[`fixtures/channels.md`](../fixtures/channels.md).

**Standard v1, 11 channels.** 16-bit channels send the coarse byte first.

| Channel | Function | Values |
| --- | --- | --- |
| 1–2 | Dimmer, 16-bit | 0 off to 65535 full |
| 3–4 | Red, 16-bit | |
| 5–6 | Green, 16-bit | |
| 7–8 | Blue, 16-bit | |
| 9 | Strobe | 0–7 open. 8–255 from 1 to 10 flashes a second, 40 ms each. Sticks flash together on the shared clock |
| 10 | Effect | The value is the effect's number. 0 Solid: plain colour from channels 3–8. 1 to 33 the effects. Values with no effect yet play Solid |
| 11 | Effect rate | 0 stopped. 1 a tenth of normal speed, 128 normal, 255 two and a half times; each step is the same ratio |

In Standard mode the colour always comes from channels 3–8, and the sticks always keep in step.

**Extended v1, 13 channels:** Standard, plus

| Channel | Function | Values |
| --- | --- | --- |
| 12 | Palette | 0–15 channels 3–8. 16 values each from 16: pink, yellow, cyan, lime, orange, violet. 112–127 auto (the party colours in turn). 128–255 channels 3–8 |
| 13 | Clock | 0–127 in step with the other sticks. 128–255 the stick's own time |

**Effect numbers** never change and are never reused; a new effect takes the next free number, so
a show written for an older fixture file never meets a different effect. The sync test pattern
(`insync`) is not on the desk. The music effects need audio reactive on in the app.

`dmx` in [State](#top-level):

| Name | Meaning |
| --- | --- |
| `state` | `"off"`, `"idle"` (Auto, no desk sending), `"waiting"` (Desk mode, nothing yet), `"live"` or `"holding"` |
| `protocol` | `"artnet"` or `"sacn"`: how the last packet came. Empty if none came |
| `universe`, `address`, `mode` | What the stick listens to |
| `packets` | Packets for its universe since it started |
| `others` | Packets for other universes |
| `bad` | Packets on the two ports that were not DMX |
| `polls` | ArtPolls answered |
| `ago` | Milliseconds since the last packet for its universe. `0` if none ever came |
| `channels` | The values last received, from the start address |

### Trying it without a desk or a stick

- `firmware/test/dmx/listen.sh` runs the stick's own decoder on a computer and prints what each of
  eight sticks would show (`--extended`, `--desk`).
- `firmware/tools/send_test_dmx.py <stick ip>` sends the channels the way a desk does.
- The simulated sticks take `--desk`, and then follow Desk mode for the sticks whose universe
  arrives.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
