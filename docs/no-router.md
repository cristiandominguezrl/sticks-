# No router

Up to 5 sticks can run with no router: one stick makes the Wi-Fi, and the other sticks and the
phones join it.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## Where this stands

No router has been in the firmware since 0.9.14.

- Hosting, joining, takeover, phones, DMX and light shows were measured on three sticks with early
  test builds. The results are [below](#test-results).
- It has since run at home with five sticks, and on a bike ride with four.
- From 0.9.21 a phone on the sticks' Wi-Fi keeps its mobile data. Seen on an iPhone; not yet tried
  on Android.
- Not yet tried with no router: [games](games.md), and [updating](updates.md) a whole set from the
  phone.

<p align="center"><img src="images/no-router/hosting.svg" alt="Stick 1 makes the Wi-Fi Sticks! Party at 192.168.4.1. Up to four more sticks and up to three phones join it." width="100%"></p>

## When to use it

| | No router | With a router |
| --- | --- | --- |
| Sticks | Up to 5 | Up to 32 |
| Extra gear | None | A Wi-Fi router, for example a travel router |
| Phones | 7 join the host stick in all, sticks and phones together: 3 phones with 5 sticks | As many as the router takes |
| Phones keep their internet | Yes, over mobile data. Seen on an iPhone; not yet tried on Android | Yes, if the router has internet |
| Firmware updates | Sent from the phone, see [Updates](updates.md#sticks-with-no-internet) | The sticks fetch them, if the router has internet |
| Light shows from a computer | Yes | Yes |
| DMX from a lighting desk | Yes | Yes |
| Home Assistant (coming soon) | No: it is on another network | Yes |

## Setting it up

<p align="center">
  <img src="images/app/no-router-setup.jpg" alt="New stick screen after tapping No router: the Wi-Fi name, its password, what to do on the phone, and Start" width="250">
  &nbsp;
  <img src="images/app/no-router-settings.jpg" alt="Network page: the Away Wi-Fi section with the Wi-Fi's name, its password and Switch off" width="250">
</p>

From a new stick, with no Wi-Fi saved:

1. Switch the stick on. It opens its setup Wi-Fi, `Setup new stick` and four characters, such as
   `Setup new stick 548C`. Join it with a phone, and the app opens.
2. Tap "No router". The app shows the name of the set's own Wi-Fi, `Sticks! Party`, and its
   password: two words and a number, such as `mangodisco42`. Tap Change to choose your own. Write
   the password down, then tap Start.
3. The stick becomes stick 1, restarts, and hosts that Wi-Fi. Join it with the phone using the
   password, and open `http://sticks.local`.
4. Switch on the other sticks. The app lists them under new sticks nearby. Tap Add all: they are
   given the set's Wi-Fi by radio and join it.

Sticks already on a router make this Wi-Fi by themselves, a minute after they join it. The app
calls it Away Wi-Fi: open the Sticks tab, then Network. When the sticks are next somewhere with
none of their saved networks in range, they use it by themselves.

| Button | What it does |
| --- | --- |
| Make it now | Makes it without waiting for the minute |
| Get this phone ready | Switches it on for two minutes, so the phone can join it once at home and knows it later |
| Change | Sets another name or password. The name always starts with `Sticks! ` |
| Switch off | Removes it from every stick |

## How a stick hosts

- The set's Wi-Fi is saved on every stick like any other network. Its name is
  `Sticks! Party` unless you change it. Its password is two words and a number, made up by a stick.
  A set made before 0.9.40 may still have the older name, `Sticks-Set-` and four characters.
- A stick goes over to it when it finds none of its other saved networks in range at power-on, or
  when the router has been gone for 45 s. It looks for the set's Wi-Fi by name,
  on channel 6, about once a second. If it finds it, it joins.
<p align="center"><img src="images/no-router/who-hosts.svg" alt="If nobody is hosting, stick 1 hosts at 2.5 s, stick 2 at 8.5 s, stick 3 at 14.5 s, stick 4 at 20.5 s, stick 5 at 26.5 s, and a stick with no number at 54 s." width="100%"></p>

- If nobody is hosting, stick 1 hosts after 2.5 s. Each higher number waits 6 s longer, so stick 2
  hosts at 8.5 s if stick 1 has not. A stick with no number waits 54 s.
- The host makes the Wi-Fi on channel 6, at `192.168.4.1`. It hands out addresses to the others,
  and answers every name with its own address, so the app opens whatever address a phone types.
- It answers a phone's "is there internet" check with yes, so the phone stays on the sticks' Wi-Fi
  and does not cover the app with a sign-in page. The addresses it hands out name no router, so a
  phone treats the Wi-Fi as a local one and keeps using mobile data for everything else.
- It sends at full power on a narrow channel, which reaches further.
- It listens for the home router every 30 s and goes back to it by itself.
- The host takes 7 others: 4 more sticks and 3 phones. That is where "up to 5 sticks" comes from.
- Once on the set's Wi-Fi, the sticks work as they do on a router: heartbeats, the leader, the
  shared clock, groups and the app are the same.

## Takeover

If the host goes off, the others notice after 6 s and look for the set's Wi-Fi again. The stick
with the lowest number hosts first, and the rest join it. In the test this took about 60 s from
switching the host off.

## Limits

- Up to 5 sticks and 3 phones.
- The set's password is shown in the app and sent to any phone on the sticks' Wi-Fi. It is the only
  password a stick sends: the sticks made it up, and a phone needs it to join.
- The firmware still has the `bench` command used for the measurements below. It is for testing
  and will be taken out.
- Sync is looser with phones or a computer on the host: see the results below.

## Test results

All on three short sticks in one room, with the test builds norouter-8 and -9 that came before
0.9.14. They are called A, B and C here; stick A hosted.

| Date | Build | What | Result |
| --- | --- | --- | --- |
| 2026-11-30 | norouter-8, -9 | Hosting after the router went away | Stick A hosted at 47–48 s |
| 2026-11-30 | norouter-8, -9 | Joining | The other two joined at 55–57 s |
| 2026-11-30 | norouter-9 | Takeover with the host switched off | Another stick hosted 60–61 s later; the third joined 6–8 s after |
| 2026-11-30 | norouter-9 | Two phones, an iPhone and an Android, for 15 minutes | Both joined and controlled the lights |
| 2026-11-30 | norouter-8, -9 | Sync between sticks, no phones | 6–8 ms on average |
| 2026-11-30 | norouter-9 | Sync with two phones on the host | 50–67 ms on average, about 220 ms at most |
| 2026-12-01 | norouter-9 | DMX and light shows from a computer | All arrived: see [DMX](dmx.md#test-results) and [light shows](light-shows.md#test-results) |

Every stick went back to the router by itself after each run.

## Not tested yet

- The measurements above, again, on the current firmware. Hosting starts faster now than in the
  table.
- Games, and updating a whole set from the phone, with no router.
- A real lighting desk with no router: the DMX tests used a test script.
- Why sync is looser with phones on the host.
- An Android phone keeping its mobile data.

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
