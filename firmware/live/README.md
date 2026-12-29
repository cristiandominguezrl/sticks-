# Live

A light show the sticks make up from the music they hear, as it plays.

<p align="center">
  <a href="../../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../../app/">App</a>
  &nbsp;·&nbsp; <a href="../">Firmware</a>
  &nbsp;·&nbsp; <a href="../../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="../../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../../docs/images/strip.svg" alt="" width="100%"></p>

## What it is

One stick listens with its microphone and makes up a light show for whatever music is playing,
from looks made for it. It is for music nobody has written cues for: a DJ, a friend's playlist, a
band.

## Where this stands

Live has been in the firmware since 0.9.21 and runs on our seven sticks. It was built and tuned
on a computer against song files (`tools/live`, `test/live`). How well it follows music
through the microphone in a room is still being judged, and has not been measured.

## How to switch it on

In the app: Effects, then **Auto DJ** in the family Follows the music. The scene's `effect` is `live`.
The stick that listens is the group's leader, as for the other music effects.

## The parts

| File | What it does |
| --- | --- |
| `src/ear.h` | The listening engine. Three bands (below 160 Hz, 300 Hz to 2.5 kHz, above 4 kHz), eight seconds of history, the tempo and where the beats fall, numbered beats, what each beat had on it (kick, snare, hat), how loud and how full the music is against the loudest of the last minutes. It carries the tempo through a breakdown for up to a minute. |
| `src/dj.h` | The director. From what the engine heard it reads the music bar by bar (still, no kick, a kick), keeps one family of looks and two colours for a chapter of the music, counts phrases of 8 bars, sets how big the look is from where the music stands, and keeps the flash and the landing for a drop. |
| `src/djlooks.h` | The looks. Six families (heartbeat, rings, tide, comets, weave, bursts) of six variations each. A look is layers that each answer one thing: the kick, the clap, the hats, and something that holds. |
| `src/live.h` | The director of 0.9.21 to 0.9.48 and how a cue is drawn. Still used for the show effects as effects of their own, and for the cue an older stick in the group draws. |
| `src/livewire.h` | What the listening stick tells the others ({t:"lv"} once a beat, {t:"lk"} for a kick between beats, {t:"le"} for a clap or a hat), and the show effects as effects of their own (`s-helix`, `s-rain`, ...). |
| `src/liveplay.cpp` | The glue to the microphone, the mesh and the strip. |
| `src/parade.h` | Draws the cues (`showDraw`), as it does for a scored song. Ten effects were added with this: helix, rain, towers, snake, shatter, ladder, tide, zipper, echo, sunrise. |
| `app/web/js/showfx.js` | The same drawing code in JavaScript, for the app's tiles and on-screen sticks. `test/showfx` checks it against the firmware. |

## The rules the director follows

- A chapter of the music has one family of looks and two colours. It ends at a breakdown once it
  has run for 96 bars with a kick, or when the music stops.
- Phrases are 8 bars, counted from the beat the kick came in on or from a drop. Each phrase brings
  the next variation of the family; from bar 5 it has a layer more; bar 8 turns round.
- How big the look is (small, middle, big) follows where the music stands between the smallest
  and the biggest the chapter has had. It changes at a phrase line, and off a line only when two
  bars in a row plainly belong to another size. Small music has the kick layer alone; the clap,
  the hats and the second colour come in as it grows.
- A stretch with no kick holds one picture that the music shapes: a line or strands, dust that
  thickens, a floor that climbs in a build.
- The first kick after the bass has been away for some seconds is a drop: acted on within 48 ms,
  the beat is moved onto it, the phrase starts there. After a real breakdown it is a landing:
  every layer, sparks on each kick, the line flashes. The line flashes at most once in 8 bars.
- The bar before a step up ends with a beat of black.
- Everything is drawn on black.

## Checking it

```sh
test/live/run.sh                      # engine, directors, the messages between sticks, every show effect and every look
test/showfx/run.sh                    # the app's drawing against the firmware's
tools/live/make_video.sh <audio> <old effect> <baked song id or -> <out.mp4> [title]
tools/live/make_reel.sh <out.mp4>     # the ten new effects side by side
```

`make_video.sh` plays a song three ways side by side: the older music effects (the first listening
engine and one of its six effects), Live, and the song's written cues when there are any. It is a
simulation from the song's file. A stick hears the room through a microphone: echoes, talking,
wind and the speaker's own sound are not in it.

`tools/live/eval.py` scores the two listening engines against analysed songs (beats within 70 ms).
On 25 dance tracks the first engine places 65.9 % of the beats and the second 77.6 %; through a rough guess at a room (`tools/live/room.h`: a hundredth of the level, hiss, echo, a speaker with nothing under 90 Hz) 61.9 % and 70.7 %.

## Known gaps

- Not measured on a stick: the microphone's level, the room, the load on the processor and the
  delay between the listening stick and the others.
- The app's Live tile and on-screen sticks show a round of the older looks, not what the sticks are doing.
- `tools/live/make_video.sh` still draws the director of 0.9.48.
- A lighting desk (DMX) cannot pick the show effects.
- The Home Assistant integration does not list them.

<p align="center"><img src="../../docs/images/strip.svg" alt="" width="100%"></p>
