# Games

Games played on the sticks, with phones as the controllers.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Where this stands

Games are in firmware 0.9.28 and later. The sticks run them by themselves: no computer and no
internet are needed.

- Five games: Puff, Stick the Landing, Up and Over, Baton and Bonfire. The last three came with 0.9.42.
- Puff and Stick the Landing have been played at home on seven sticks on a router.
- Not yet tried: two real phones playing each other (the second player was simulated), and games
  with [no router](no-router.md).

## Playing

<p align="center">
  <img src="images/app/games.jpg" alt="Games tab: 6 sticks ready, with five games to pick from, and a button for the scores" width="250">
  &nbsp;
  <img src="images/app/game-puff.jpg" alt="Puff's page: how to play, a drawing of which stick shows what, the house record, and the Tutorial and Play buttons" width="250">
</p>

1. Open `http://sticks.local` on the sticks' Wi-Fi and tap the Games tab. Anyone on the same
   Wi-Fi can do the same on their own phone.
2. Type a name, pick a game, and take a seat. A second player joins from their phone.
3. Tap Tutorial to practise first, or Play to start a round. Look at your stick, not the phone:
   the phone is only the button.

During a round the game uses the sticks, and they go back to their lights when you leave the
game's page. A seated player can tap any stick that is on to play on that one. Otherwise the game
picks sticks from the group with the most sticks on, and puts a stick that shows the score beside
each player's stick when there are enough.

## The games

| Game | How it is played | Players | A round |
| --- | --- | --- | --- |
| **Puff** | Each tap sends a puff of light up your stick. A puff that hits your light bumps it up; left alone, the light sinks. Keep it between the two white lines to score | 1 or 2 | 60 s |
| **Stick the Landing** | A light falls down your stick, five times, faster each time. One tap stops it. The closer above the white ring it stops, the more it scores. Past the ring it breaks and scores nothing | 1 or 2 | About 26 s |
| **Up and Over** | Your light runs up one stick and down the next, along the row and back. Tap as it reaches each end. On time makes it faster; a miss makes it stall | 1 or 2 | 90 s |
| **Baton** | Slide your thumb up and down and your light follows. Stay on the white mark as it moves with the tune. On the mark, your light turns gold | 1 or 2 | 45 s |
| **Bonfire** | A white tick at the foot of every stick is the beat. Everyone taps on it. Each tap on the beat throws a spark and lifts the fire; blue rain beats it down | 1 to 8 | 60 s |

Each game has its own ways to play:

| Game | Alone | Against each other | Together |
| --- | --- | --- | --- |
| Puff | Solo | Versus | Together |
| Stick the Landing | Solo | Versus | Together |
| Up and Over | Time trial | Race | Together. The round can run to 150 s and ends at the third miss |
| Baton | Solo | Versus | Duet |
| Bonfire | Everyone, also with one player | Two fires, in two teams | Everyone, round one fire |

## Tutorials

Each game has a tutorial of a few steps. It is played on a real stick, and the phone shows a small
live picture of that stick, so a new player can learn it before looking up.

## Scores

The Scores link on the Games tab shows tonight's scores and wins, and the house record for each
game.

- The house record is saved on every stick, so it is the same whichever stick runs the game.
- Tonight's scores and wins are kept only by the stick running the game, and clear when it
  restarts.

## Sounds

The phone plays short arcade sounds, made in the page as the game goes. There are no sound files.

## How it works

- The stick that answers at `sticks.local` runs the game: who is seated, the rules, the round and
  the scores.
- Fifty times a second it tells each stick in the game what to draw, in one small message: where
  the player's light is, the puffs, the lines, a score. Each stick draws its own picture from
  that, so nothing as large as a picture crosses the Wi-Fi.
- A stick that hears nothing from the game for 0.6 s goes back to its lights.
- Phones talk to the game through the app's own connection.

The messages are in [interface: Games on the sticks](interface.md#games-on-the-sticks). The code
is in [`firmware/src/gamecore.h`](../firmware/src/gamecore.h) (the rules and the drawing),
[`gamehost.h`](../firmware/src/gamehost.h) (the room and the scores) and
[`app/web/js/games.js`](../app/web/js/games.js) (the Games tab).

## Try it without sticks

The simulated sticks can run the same game code on a computer. Needs Node 18 or newer, a C++
compiler, and ArduinoJson, which PlatformIO downloads on the first `pio run` in `firmware/`.

```sh
c++ -std=c++17 -O2 -I firmware/.pio/libdeps/mini/ArduinoJson/src firmware/test/games/hostsim.cpp -o hostsim
cd app
node mock/server.mjs --gamesim ../hostsim
```

Then open http://localhost:8794/#games. The pictures on this page were made this way.

## Known gaps

- A long stick that runs the game sends about 31 messages a second, not 50.
- [`firmware/test/games/run.sh`](../firmware/test/games/run.sh) checks the rules against a
  reference version of each game, tick by tick. The reference games are not in this repository
  yet, so that check does not run on GitHub.
- Up and Over, Baton and Bonfire have been checked against their reference versions in simulation, not yet played on a full set.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
