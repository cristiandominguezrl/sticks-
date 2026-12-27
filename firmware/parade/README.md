# Songs and pads

Songs whose lights the sticks play by themselves in time with the music, and eight effects played by hand.

<p align="center">
  <a href="../../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../../app/">App</a>
  &nbsp;·&nbsp; <a href="../">Firmware</a>
  &nbsp;·&nbsp; <a href="../../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="../../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../../docs/images/strip.svg" alt="" width="100%"></p>

## What it is

A song, here, is a list of timed light cues: at this moment this look, at that moment a burst. It
holds no music. The phone plays the music from a file of its own, tells the sticks where the music
is, and every stick then plays the cues by itself on the shared clock. The phone may lock, and
nothing as large as a picture crosses the Wi-Fi.

Open the app's [Live tab](../../app/#live) to play the pads. Tap Songs to see the scores.

## Where this stands

- Songs and pads have been in the firmware since 0.9.21. They were used on a bike ride with four
  sticks and a speaker.
- From 0.9.34 songs are stored on the stick, in a part of its memory that a firmware update does
  not touch. Seven sticks kept theirs through the update to 0.9.37.
- A released firmware holds no songs, and this repository holds none except three made-up test
  songs. A cue list is timed from a piece of music, so everyone makes their own, for music they
  have.
- The app has no screen for writing a song or for putting songs on the sticks. Both are done from
  a computer, as below.
- [Pad tests](../test/parade/pads.mjs) run without songs or a controller. The full
  [song tests](../test/parade/run.sh) need external song data. Check the effects on real
  strips before relying on the preview.

## Putting songs on the sticks

Needs Python 3, and a computer on the same Wi-Fi as the sticks.

1. Make a folder for your songs with a folder `cue-shows` inside it. Put one `.json` file per song
   there, in the [format below](#the-format-of-a-song-file). The songs are listed in file-name
   order.
2. Tell the tools where the folder is:

```sh
export PARADE_SONGS="/path/to/your/songs"
```

3. From `firmware/`, send them to each stick by its address, which the app shows on the stick's
   page:

```sh
python3 tools/songs_send.py 192.168.1.51 192.168.1.52
```

The tool checks every song file, packs them into one small file, sends it, waits for each stick to
restart and reads back how many songs it has. A song file with a mistake stops it with the file
name and the cue's number.

| Command | What it does |
| --- | --- |
| `python3 tools/songs_send.py <address> ...` | Packs the songs and sends them |
| `python3 tools/songs_send.py --file songs.bin <address>` | Sends a file packed earlier |
| `python3 tools/songs_send.py --clear <address>` | Removes the stored songs from a stick |
| `python3 tools/parade_bake.py --blob songs.bin` | Only packs the songs into `songs.bin` |

A stick has room for 64 KB of songs with a spare copy, so a file that arrives damaged leaves the
old songs as they were, or for 128 KB without the spare.
Songs are not changed while a song plays or an update runs.

A firmware you build yourself can also hold songs: with `PARADE_SONGS` set, `pio run` packs them
into the firmware. Stored songs win over those. The app does not offer a released version to a
stick whose songs are only in its firmware, because the update would take them away: store them
first.

## Playing a song

In the app's Live tab, "Add music files" picks the music from the phone. A file is matched to a
song when its name holds the song's `id` or `title`. Play starts the music and the lights
together, and the app keeps them together. "Speaker delay" moves the lights for a wireless speaker
that plays late.

A song with no music file can be started by hand for music playing somewhere else.

## The format of a song file

```json
{
  "id": "my-song",
  "title": "My Song",
  "durationMs": 214000,
  "beats": [480, 980, 1480],
  "cues": [
    { "at": 0, "type": "look", "effect": "thump", "color": "pink", "brightness": 0.8, "speed": 1, "group": "all" },
    { "at": 8000, "type": "look", "color": "white", "group": "left" },
    { "at": 16000, "type": "cue", "kind": "burst" },
    { "at": 30000, "type": "off", "group": "odd" }
  ]
}
```

| Field | Rule |
| --- | --- |
| `id` | 1 to 11 characters: `a-z`, `0-9`, `-`. Unique across the files. A phone's music file is matched to the song by its name holding the id or the title |
| `title` | Text, at most 60 bytes. Defaults to the id |
| `durationMs` | 1000 to 3600000. After it the sticks go back to their scene; nothing starts the next song but the phone |
| `beats` | Optional. Times in ms, rising, each within 65535 ms of the one before, at most 65535. Stored as 16-bit gaps. While the song plays they drive the music effects (thump, meter, sparks, hop, beatrelay, beatripple) in place of the microphone, whether or not Audio is on |
| `cues` | In time order (equal times allowed) |
| `cues[].at` | ms of song time, 0 to `durationMs` |
| `cues[].type` | `look`: sets what the targeted sticks show until their next look. `cue`: a one-shot cue (`kind`) on the targeted sticks. `off`: the targeted sticks go dark until their next look |
| `cues[].effect` | `look` only. An effect id from `src/effects.h` |
| `cues[].color` | `look` only. `auto`, `white`, `pink`, `yellow`, `cyan`, `lime`, `orange`, `violet` or `#rrggbb` |
| `cues[].brightness` | `look` only. 0 to 1 |
| `cues[].speed` | `look` only. 0 to 2.5 |
| `cues[].kind` | `cue` only. `run`, `wave`, `burst` or `pop` |
| `cues[].group` | `all` (default), `odd`, `even`, `left`, `right` |

### Show effects (`"type": "fx"`)

```json
{ "at": 16000, "type": "fx", "prog": "chase", "a": "#ff4fa3", "b": "#7a5cff", "beats": 4,
  "width": 0.5, "count": 2, "brightness": 0.9, "flags": ["bounce", "hit"], "group": "all" }
```

An `fx` cue starts a show effect on the targeted sticks; it runs until their next `look`, `fx` or
`off`. The sticks of the line draw one picture between them: each works out its own part from the
song's time, the baked beats and its place in the line (`src/parade.h`, "show effects"), so light
travels from stick to stick with nothing sent. Brightness, the fade between effects and the power
limit are the ordinary effect path's.

| Field | Rule |
| --- | --- |
| `prog` | `wash`, `twinkle`, `pulse`, `chase`, `sweep`, `rise`, `ping`, `stack`, `checker`, `build`, `firework` |
| `a`, `b` | The two colours, `#rrggbb`. `b` defaults to `a` |
| `beats` | The period in beats, 0.25 to 63.75 in quarters (default 4). Counted from the cue, on the song's beats |
| `width` | 0 to 1 (default 0.5); what it sets depends on the effect |
| `count` | 0 to 15 (default 0); depends on the effect |
| `dark` | `build` only, in place of `width`: beats of darkness before the next cue, 0 to 8 |
| `brightness` | 0 to 1 (default 1) |
| `flags` | Any of `reverse` (the line mirrored), `bounce` (there and back), `hit` (a flash of the whole line at the cue, gone in a beat and a half), `sparkle` (twinkles over it), `blocks` (hard-edged blocks in steps: `rise`, `sweep`), `down` (stick drawn top to bottom), `base` (colour `b` held low where the effect would leave the stick dark) |
| `group` | As for a look |

| `prog` | What it shows | `width` | `count` |
| --- | --- | --- | --- |
| `wash` | `a` and `b` drifting up the sticks and across the line, breathing | how much of the a-b-a run one stick shows | |
| `twinkle` | `a` held low, single pixels twinkling | how many | |
| `pulse` | a column kicked up from the floor every period; the tallest moves one stick on each time; the columns grow over the cue | height | |
| `chase` | a comet up stick 1, then 2, 3, 4, one period for the line; `bounce`: and back down | tail | 2: two comets |
| `sweep` | a bar of light crossing the line; `bounce`: there and back; `blocks`: one stick a period, in steps | how wide | lean in half sticks: the bar slants and climbs |
| `rise` | bands climbing every stick, each stick a step behind: diagonals; `blocks`: a marquee of six blocks | tail | bands a stick (default 2) |
| `ping` | one half of the line against the other, swapping every period | | 0 left/right, 1 outer/inner, 2 odd/even |
| `stack` | the sticks fill one after another over a period in `a`; the next period `b` takes them back | level of `b` | |
| `checker` | six blocks a stick in `a` and `b`, swapping every period | | 0 checkerboard, 1 whole sticks, 2 rows |
| `build` | over the whole cue: a climbing fill, bands that climb faster and faster, the level rising; then dark | | |
| `firework` | every period a rocket climbs one stick and bursts; the neighbours catch some | | |

A drop is two cues: a `build` with `"dark": 1`, then at the landing any effect with the `hit` flag.

A look sets only the fields it names; the others stay as the stick's previous look left them, and
before a stick's first look, as its scene. Unknown fields are refused, so a typo is caught.

## The pads

Live shows all eight pads in two columns and four rows, in the order below, read from left
to right.
The pads work with or without a song. The timing below comes from [`src/parade.h`](../src/parade.h).

| Pad | `id` | Gesture | What the sticks do |
| --- | --- | --- | --- |
| Charge | `charge` | Hold and release | Light gathers at the base and reaches full charge in 6 seconds. Hold longer to fill the stick. Let go to send the light upward. |
| Fireworks | `fire` | Tap | Bursts spread across the group. All sticks burst together at 3 seconds and fade by 4.3 seconds. |
| Storm | `storm` | Hold | White and gold glitter builds over the lights. The sparks fade over 450 ms when you let go. |
| Comet | `comet` | Tap | A white head climbs every stick in 340 ms. Its trail and the glow at the tip fade over 650 ms. Two Comets can overlap. |
| Blackout | `black` | Hold | The underlying lights go dark from the top down in 140 ms. Other pads still play. Release to bring the lights back from the bottom in 110 ms. |
| Sides | `sides` | Hold | The two halves of the group alternate on the beat. Without a song they start at 120 beats per minute and speed up after 2 seconds. |
| Blinders | `blind` | Hold | Every stick fades up to steady warm white in 90 ms. Release to fade out over 180 ms. |
| Kick | `kick` | Tap | A pulse rises from the floor and fades in 320 ms. A new tap replaces the previous pulse. |

The phone refreshes each hold every 250 ms. A stick releases the hold if 600 ms pass
without a refresh. The sticks use a shared start time so they stay in step. The power
limit still applies. See [Songs and Live pads](../../docs/interface.md#songs-and-live-pads)
for the `hit` command and timing on the group clock.

## Halves and every other stick

Resolved on each stick from its place in the line of lit sticks (the app's order, the same order
cues travel in; these are not the app's groups): position `p` of `n`, counted from 1 at the left.

- `odd`: p = 1, 3, 5 ...; `even`: p = 2, 4, 6 ...
- `left`: the first half, `right`: the second half. With an odd count the middle stick is in both
- a stick alone is in every group

Four sticks: odd 1 and 3, even 2 and 4, left 1 and 2, right 3 and 4.

## How the sticks keep together

- The stick the phone talks to turns `pos` into an anchor on the shared clock (anchor = clock -
  pos + lead), raises the show's epoch and passes `{t:"shows", e, s, a, p}` to its group through
  the command relay. A re-sync less than 15 ms off keeps the old anchor, so nothing jumps. When
  the song took over from another, the state also carries `f` (that song's id), `fa` (its anchor)
  and `x` (the shared clock at the change); a stick that does not know them ignores them.
- Every stick playing a song passes the same state on about every 3 s (staggered by stick number),
  and a stop for 12 s after it. A stick takes a state with a higher epoch, or any playing state when
  it has heard none since it started, so a stick that restarts mid-song rejoins.
- Song time is clock - anchor. The look and the effect's time come from it, so the effects stay in
  step between sticks. Cues fire on each stick at their time; they are not relayed.
- Live frames and a lighting desk still take precedence over a song, as over a scene. Nothing is
  written to the saved scene or to flash.

## Looking at a song without sticks

Needs Python 3 and a C++ compiler. From `firmware/`:

```sh
python3 tools/parade_preview.py
```

It draws every song into `parade/previews/` as a picture, using the same code the stick runs, for
four sticks. Time runs left to right, 30 s a row; in a row the four sticks are stacked with
stick 1 at the bottom, so a comet climbing stick 1, 2, 3, 4 is one rising line. Beats are the grey
marks under a row, cues the white ones.

## Test songs

[`test-songs/`](test-songs/) holds three made-up songs for trying things: `test-a`, `test-b` and
`test-fx`, which plays every show effect for 6 seconds each. They are not timed to any music. A
build holds them only when made with `PARADE_TESTS=1`.

## A second kind of song

A stick can also play a fuller kind of song, drawn from a description of the music itself in the
way Sticks! Composer draws a show
([`src/score2.h`](../src/score2.h), [`tools/score2/`](../tools/score2/)). It is an experiment: the
songs are large, and making one needs Composer's analysis of the music. Composer is coming soon. It is not written up for
others to use yet.

<p align="center"><img src="../../docs/images/strip.svg" alt="" width="100%"></p>
