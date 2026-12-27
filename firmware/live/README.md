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
with the same looks and rules as a [song with written cues](../parade/). It is for music nobody
has written cues for: a DJ, a friend's playlist, a band.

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
| `src/live.h` | The director. From what the engine heard it decides the class of the music bar by bar (still, calm, mid, high), picks three looks for a section and plays them in the scored show's order, builds when the music climbs with no kick, lands on the first kick after a breakdown, goes dark in a hush before a drop. Its output is FX cues, the same thing a scored song is made of. |
| `src/livewire.h` | What the listening stick tells the others ({t:"lv"} once a beat, {t:"lk"} for a kick between beats), and the show effects as effects of their own (`s-helix`, `s-rain`, ...). |
| `src/liveplay.cpp` | The glue to the microphone, the mesh and the strip. |
| `src/parade.h` | Draws the cues (`showDraw`), as it does for a scored song. Ten effects were added with this: helix, rain, towers, snake, shatter, ladder, tide, zipper, echo, sunrise. |
| `app/web/js/showfx.js` | The same drawing code in JavaScript, for the app's tiles and on-screen sticks. `test/showfx` checks it against the firmware. |

## The rules the director follows

- A look is held for 2 bars with a kick and 8 when the music is quiet.
- A stretch with no kick (a breakdown, a slow burn, a crescendo) holds ONE look from its first bar
  to the break that ends it. The look is not swapped: its speed (0.7 to 2 times), level, width
  and what lies over it (the second colour, then sparkle) follow how far the music has come since
  the stretch began (`Show::drive`, `live::prep`). The eight looks used for this move without
  showing where the beat is.
- A section takes three looks: A, B, A the other way round with the colours swapped, then the third.
- A section with a kick that runs on builds for 2 bars and lands again every 16 bars.
- A change of class takes two bars that say the same. Up from no kick is believed after one bar
  only when the kick was on all four beats. A section with a kick stays at least four bars.
- The first kick after the bass has been away for some seconds is a drop: acted on within 48 ms,
  the beat is moved onto it, the bar starts there, the line flashes.
- Colours are two neighbouring hues. They move a little with every section and further when the
  music stops and another track starts.

## Checking it

```sh
test/live/run.sh                      # engine, director, the message between sticks, every show effect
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
- The app's Live tile and on-screen sticks show a round of looks, not what the sticks are doing.
- A lighting desk (DMX) cannot pick the show effects.
- The Home Assistant integration does not list them.

<p align="center"><img src="../../docs/images/strip.svg" alt="" width="100%"></p>
