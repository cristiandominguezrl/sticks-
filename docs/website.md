# Using sticks.party

What is on the website, [sticks.party](https://sticks.party), and how to use it to build a stick,
set it up and keep it up to date.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Finding your way around

The bar at the top of every page has Build one, Set up, Firmware and 3D prints. Everything else
is under Menu.

| To do this | Open |
| --- | --- |
| See what to buy and print | [Build one](https://sticks.party/build/), then [PVC stick 5 ft](https://sticks.party/build/pvc-stick/) |
| Download the 3D print files | [3D prints](https://sticks.party/prints/) |
| Put new sticks on a Wi-Fi | [Set up](https://sticks.party/setup/) |
| Update your sticks, or read what changed | [Firmware](https://sticks.party/firmware/) |
| Try the games in the browser | [Party games](https://sticks.party/games/) |
| Use a lighting desk | [DMX control](https://sticks.party/dmx/) |
| Fix a problem | [Help](https://sticks.party/support.html) |
| Send a message | [Write to me](https://sticks.party/#hi) |

The website does not control the sticks. That is done in the [app](../app/), on the same Wi-Fi as
the sticks.

## Update the firmware

An update takes a few minutes and needs the sticks plugged in and switched on. The app comes with
it. Nothing is installed until you confirm.

**From the app**

1. Put your phone on the same Wi-Fi as the sticks and open the iPhone app, or
   `http://sticks.local` in a browser.
2. If **Update available** is showing, tap **Update**. If not, open the Sticks tab, then Firmware.
3. Check the list of sticks and tap **Update** to confirm.
4. Keep the app open and the sticks powered. They restart one at a time.

**From the website**

1. On the same Wi-Fi as the sticks, open [Firmware](https://sticks.party/firmware/).
2. Tap the yellow button, "Update your stick clicking here". It opens the update screen on your
   own stick.
3. Carry on from step 3 above.

If the button opens nothing, the phone or computer is not on the sticks' Wi-Fi.

The same page has the firmware as a file, under "Download the firmware file". Most people never
need it. It is for sticks with firmware older than 0.9.30, see
[Updates](updates.md#a-stick-with-firmware-older-than-0930). The changelog below it lists what each
version changed.

## Set up new sticks

The [Set up](https://sticks.party/setup/) page asks how many sticks you have and shows the steps as
moving pictures. In the iPhone app, tap **+** and it takes you through them. In a browser:

**Up to 5 sticks, with no router**

1. Plug the sticks in. A new stick shows a soft yellow light walking up.
2. In your phone's Wi-Fi settings, join the network of one stick. Its name starts with
   `Setup new stick`. The app opens.
3. Tap **No router**. Write down the password it shows, then tap **Start**.
4. Join the sticks' own Wi-Fi, `Sticks! Party`, with that password and open `http://sticks.local`.
5. The app lists the other sticks as new sticks nearby. One tap adds them all.

**With a router, for up to 32 sticks**

1. Follow steps 1 and 2 above.
2. Pick your Wi-Fi from the list and type its password.
3. Put the phone back on that Wi-Fi and open `http://sticks.local`.
4. Add the other sticks with one tap.

More about both ways: [No router](no-router.md) and
[Firmware](../firmware/#giving-a-new-stick-the-wi-fi-login).

## Build a stick

[PVC stick 5 ft](https://sticks.party/build/pvc-stick/) is the parts list, grouped by shop. Set how
many sticks you are building and the amounts change to match. Tick **Got it** beside a part once
you have it. The same parts are described in [Hardware](../hardware/).

## Get the 3D print files

[3D prints](https://sticks.party/prints/) shows every printed part in 3D. Drag to turn it. Beside
each part are its print time, the filament it takes and its STL files to download. The print files
are kept only on the website, not in this repository.

## Play the games

[Party games](https://sticks.party/games/) has all five games to play in the browser, without
sticks. Two people can play on their phones. On real sticks, the games are in the app: see
[Games](games.md).

## Use a lighting desk

[DMX control](https://sticks.party/dmx/) explains the channels a stick listens to and lists the
effects by number. It has fixture files to download for desks that read GDTF, for QLC+ and for the
Open Fixture Library. This repository keeps the files too, in [`fixtures/`](../fixtures/). See [DMX](dmx.md) for the
settings on the stick.

## Sign in

[Sign in](https://sticks.party/account/) works with Apple, Google or a code sent by email. It is
optional: the lists, downloads, setup steps and updates on this page work without it.

## Coming soon

Composer, the remote and Home Assistant are marked "soon" on the website. They are not available
yet.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
