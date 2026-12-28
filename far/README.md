# Remote Control

How a phone that is away from home reaches the sticks: change the effect, the color or the
brightness from anywhere, as long as one stick of the group is plugged in and on its router.

- [`worker.js`](worker.js) is the relay, a Cloudflare Worker at `sticks.party/far/*`. Each stick
  keeps one line open to it, and a phone asks it for a line to a stick.
- The stick's side is [`firmware/src/far.h`](../firmware/src/far.h). The sealing itself, with no
  hardware in it, is [`firmware/src/farwire.h`](../firmware/src/farwire.h).
- [`lib/wire.mjs`](lib/wire.mjs) is the phone's side in JavaScript. The iPhone app does the same
  with CryptoKit; this file is the reference it is checked against.
- What goes over the wire is in
  [the interface document](../docs/interface.md#control-from-afar).

From firmware 0.9.45.

## Who can control a stick

A phone earns it at home, in the same step that links the stick to an account. On the same Wi-Fi as
the stick, the app asks it to show three colors and the person taps the colors they see. The stick and
the phone swap public keys with that answer. From then on that phone reaches that stick from
anywhere.

The account decides whose stick it is, and can only take phones away: unlinking a stick makes it
forget them all, and so does linking it to somebody else, but for the new owner's. Neither the account's server
nor the relay ever holds a key that controls a stick, so neither can let a phone in. A second phone
of the same person taps the colors once too.

Three colors out of six, no two alike side by side, one try. The first two misses cost nothing; then
the stick waits, twice as long after each one, up to a day. Someone in the house who cannot see the
stick has one chance in 150 each time.

It is one stick at a time. A command still reaches the whole group, because the stick with a line
passes it on the way it does at home.

## What the relay can and cannot do

The sticks cannot use https, so a stick's line is plain http, like its update check. That is safe
here because nothing readable travels on it:

- Every message between phone and stick is sealed with a key only those two have (made from
  their key pairs when it let the phone in, fresh for every session). The relay and anyone on the network
  path see sealed bytes. They cannot read a command, change one, make one, or play an old one
  again.
- A stick proves who it is to the relay with its own key. The relay remembers the first key it
  saw for a stick and turns any other away.
- A stick tells the relay which phones it listens to, by their public keys. Only a phone that
  proves it has one of those keys gets a line to that stick, or learns whether it is online.

What someone watching the network can see: that a stick with this id has a line open, when
messages pass, and how long they are.

The relay stores one thing: each stick's public key. It stores nothing about phones. The list of
phones a stick names lives with that stick's open line and is gone when the line closes. Its logs
are switched off.

## What works from afar

On and off, effect, color, brightness, speed, for one stick or its group, recalling a saved look,
and stopping a song. The phone sees the scene and the sticks change live.

Not from afar: starting songs or games, Live pads, firmware updates, Wi-Fi settings, letting in or
forgetting a phone. A stick refuses those, and the app says it isn't available during Remote Control.

## Memory

The far link is the first thing a stick drops when memory is short: the line is not opened, a
phone is told to ask again, and if memory stays short the line is closed and its task ends until
there is room. A stick that has let no phone in runs none of it.

## Trying it

```sh
firmware/test/far/run.sh            # the sealing code, and stick and phone agreeing byte for byte
node far/test/relay.test.mjs        # the relay, with a stand-in for Cloudflare
cd far && wrangler dev --port 8787  # the relay on this computer, then:
                                    # (a wrangler older than wrangler.toml's date wants --compatibility-date with a date it knows)
node far/test/live.mjs http://127.0.0.1:8787    # a pretend stick and phone through it
node far/test/live.mjs https://sticks.party     # the same through the real one
```

`tools/phone.mjs` is a phone for the bench: a real stick lets it in at home and then it reaches
it through the relay (`link`, `sticks`, `hello`, `send`, `listen`, `forget`). Its key file
controls the sticks that let it in, so it is kept out of this repository. A firmware built with
`-DFAR_BENCH` tells the linking colors in `GET /api/link`, so a bench needs no eyes on the
stick. Never ship that flag.

Never give `tools/pretend.mjs` a real stick's id: the relay would remember the pretend stick's
key and turn the real one away.

## Putting it on Cloudflare

`wrangler deploy` in this folder. It needs no secrets, one Durable Object class (`Far`, one
object per stick, asleep while nothing is said) and the route `sticks.party/far/*`. On the free
plan a stick's open line costs nothing while it is quiet; a connection counts as one request and
twenty messages from a phone or a stick count as one more.
