# Updates

The firmware includes the Sticks! web app. One update installs both.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Updating

Open Sticks! on the same Wi-Fi as your sticks.
If the app is older than 0.9.40,
start in **Sticks → Firmware** for this first update. Versions before 0.9.30
need an [update file](#a-stick-with-firmware-older-than-0930).

1. The yellow **Update available** banner shows the version and the name or number of
   sticks ready. Tap **Update**. You can also open Firmware
   to read the release notes.
2. Check the names and groups. Offline sticks are listed separately. Tap **Update**
   to confirm. If the list changes, the app asks you to review it again.
3. Keep the update screen open until every stick is done, with the sticks powered. Each one
   restarts in turn. If you leave or the phone locks, the stick being updated finishes and the
   rest wait. Come back within ten minutes and the update carries on. After that, or if the app
   was closed, tap **Resume**. A stick that drops off for a moment is tried again.

Tap **Later** to hide the banner for this visit. The mark on the Sticks tab remains.
The banner returns if another eligible stick joins, or when you reopen the app.
An offline stick never starts an installation just because it reconnects.
Finish a game or stop a show before updating.

The update covers eligible online sticks across all groups on the same channel.
Names, numbers, order, Wi-Fi, groups and scores in storage are kept.
Custom builds with songs baked into the firmware need those songs saved to the stick
before updating. The app holds a stick back when it cannot verify song storage.

## How a stick finds a new version

- The stick checks for a new version five seconds after joining or rejoining a router.
  On success it checks again in twelve hours. On failure it retries after 30 seconds,
  two minutes, ten minutes and then once an hour. The stick-hosted network skips this check.
- The app checks firmware when opened, when brought back to the foreground, when a
  stick joins and periodically while open. **Check again** requests a fresh check.
- A check only looks for an update. Installation requires your confirmation.
  The stick checks the signed file before switching to the new version.

## Sticks with no internet

With [no router](no-router.md), or on a router that has no internet, the sticks cannot reach
sticks.party. The phone can stand in:

- Whenever the phone has internet and the app is open, the app fetches the newest version and
  keeps it on the phone.
- Next time the phone is on the sticks' Wi-Fi, the Update screen offers that version and says
  "Sent from this phone". The phone sends it to each stick, and each stick checks it the same way
  as a download.

## What keeps an update safe

- Only versions published here are taken. Every released version is signed with the Sticks!
  release key. A stick checks the signature before it switches, and throws the file away if it
  does not match. The download itself is plain `http`, because the board's software cannot do
  `https`; the stick uses the signature to verify the download.
- A version that does not start goes back. A new version starts on trial. If it does not stay
  up for a minute, three starts in a row, the stick goes back to the version it had before, by
  itself. The Update screen then says that stick "went back to the old version".
- A stick keeps two copies of the firmware. The new one is written beside the one that is
  running, so a download that stops half way changes nothing.

## A stick with firmware older than 0.9.30

Older sticks have no Update screen yet. They need one last update from a file:

1. Download `sticks-0.9.50.bin` onto the phone or computer, from the
   [releases page](https://github.com/cristiandominguezrl/sticks-/releases/tag/v0.9.50) or from
   `https://sticks.party/firmware/sticks-0.9.50.bin`.
2. On the sticks' Wi-Fi, open `http://sticks.local`, go to the Sticks tab, and under Firmware choose
   the update file.
3. Update all the sticks. After that, updates are one tap.

## Installing a file by hand

"Choose an update file" at the bottom of the Update screen takes a firmware file from the phone.
It is for trying a build of your own.

- A stick running a released version takes a file that is not signed only in the first two
  minutes after it is plugged in. Whoever can unplug a stick can always put their own firmware on
  it; nobody else on the Wi-Fi can.
- A stick running a build made on a computer takes any file.

## Test versions

A version published as a pre-release is a test version. It goes only to sticks that were set to
take test versions (the "beta" channel), which is how a new version is tried on one stick before
every stick is offered it. Sticks on that channel get regular releases too. Every other stick is on the
"stable" channel and gets only regular releases. How to set the channel is in
[interface](interface.md#firmware-updates).

## Publishing a version

For whoever maintains the firmware. Publishing a release on GitHub puts it on the website and
offers it to the sticks:

1. Set `FW_VERSION` in [`firmware/platformio.ini`](../firmware/platformio.ini) and commit.
2. Build it on the computer that has the release key, with no Wi-Fi login and no songs in it and
   with `-DSTICK_RELEASE_BUILD`, and name the file `sticks-0.9.50.bin`. Sign it:

   ```sh
   openssl dgst -sha256 -sign firmware-signing-key.pem sticks-0.9.50.bin | openssl base64 -A > sticks-0.9.50.sig
   ```

3. Publish a GitHub release with the tag `v` and that version, for example `v0.9.50`, and both files
   attached. Lines of the description that start with `- ` become the "what is new" list in the app
   and on the website. Tick "pre-release" for a test version.

The [Publish workflow](../.github/workflows/publish.yml) then hands the release to a small Cloudflare
Worker ([`firmware/feed`](../firmware/feed/worker.js)), which checks the signature and the version
and puts the release where the sticks look. If something is wrong, nothing is published and the run
in the Actions tab says what. Rewording a release brings the new notes over. Making a pre-release a
regular release offers it to every stick.

GitHub holds no secret for this. The release key stays on the maintainer's computer, and the worker
knows the workflow by the token GitHub signs for each run.

| File at `sticks.party/firmware/` | Contents |
| --- | --- |
| `stable.json`, `beta.json` | The newest version on each channel: version, date, size, signature and notes |
| `releases.json` | Every version, newest first. The website's changelog is drawn from it |
| `sticks-x.y.z.bin` | The firmware file |

A changed copy of this project needs its own key and its own place for the files: the public half
of the key is in [`firmware/src/fwkey.h`](../firmware/src/fwkey.h), and the address the sticks
look at is at the top of [`firmware/src/fwupdate.cpp`](../firmware/src/fwupdate.cpp).

## Known gaps

- There is no released file for a new board's first flash over USB. Build the firmware and flash it,
  see [Firmware](../firmware/#putting-a-released-version-on-a-board).
- Updating a whole set with no router, from the phone's saved copy, has not been tried.
- The app has no switch for the test channel. It is set with a request, see the interface page.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
