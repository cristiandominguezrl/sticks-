# Sticks! dashboard

Where the sticks check in, and the private dashboard that shows them: how many are on, how long
they were lit and with what, hour by hour and stick by stick, how healthy they are, which firmware
they run, and where and whose they are. Opening a stick shows every single check-in it sent.

- [`worker.js`](worker.js) is a Cloudflare Worker. It takes check-ins at
  `http://sticks.party/fleet/checkin` and serves the dashboard and its data at
  `https://dashboard.sticks.party`, which Cloudflare Access keeps private. (The folder, the worker
  and the check-in address keep the name "fleet": sticks already report there.)
- [`links.js`](links.js) links sticks to people's Sticks! accounts, for the pages on sticks.party.
- [`schema.sql`](schema.sql) is its database (Cloudflare D1).
- [`public/`](public/) is the page: `app.js` the dashboard, `stick.js` one stick, `charts.js` the
  charts (plain SVG, no library), `wear.js` how worn a stick is, `data.js` what it reads, `words.js` how it says things, and
  `demo.js` a made-up fleet.
- The stick's side is [`firmware/src/fleet.h`](../firmware/src/fleet.h). What goes over the wire
  is in [the interface document](../docs/interface.md#the-logbook-and-check-ins).

## What a stick shares, and what it does not

Checking in is off on every stick until its owner links it to their account,
or someone on its network switches it on. A stick that
checks in sends its id, firmware version, number, group id, LED count, Wi-Fi signal, free memory
and its logbook: seconds powered, seconds lit, by what and how brightly, and how many times it started and why.

It never sends a name, a Wi-Fi name or password, an address, a song, or anything a person typed.
The server notes the town the connection comes from, as Cloudflare reports it, and does not keep
the internet address.

The sticks cannot use https, so a check-in travels as plain http, like the firmware updates do.
Anyone on the network path can read one, which is why nothing personal is in it. Nobody can fake
one or replay one: each stick signs its check-ins with a key that never leaves it, the server
remembers the first key it sees for each stick, and every check-in carries the next number.

There are no secrets in this folder. The database's contents are private; its layout is not.

## Sticks linked to accounts

A person links a stick by tapping the three colors it shows
([how](../docs/interface.md#linking-a-stick-to-an-account)). The dashboard then shows whose stick it
is, by name and email, and what it reports from then on. Unlinking it erases both, and the stick
stops reporting. The link page says so before anyone links.

The server also knows a link that does not share (`share` false): it keeps the owner, erases the
reports and takes no new ones, and the stick asks once a day whether that changed. No page offers it.

A stick in the inventory (one its builder confirmed) keeps what its builder wrote there when it is
unlinked: its number, name, keeper and notes. What it reported goes, like any other stick's. The hours a stick added to the whole fleet's totals stay; they name
no stick. One line stays for a stick that was ever linked: its id, its key and the number of its last
ticket. With nobody in it, that line is how the stick hears that it must stop.

These take the person's sign-in as `Authorization: Bearer <token>` and answer pages on sticks.party
and the iPhone app only:

- `GET /fleet/mine`: their sticks, as `{ok, sticks}`. Each has `id`, `number`, `name`, `linkedAt`
  and `share`, and while it shares `lastSeen`, `on`, `litSeconds` and `firmware`. `name` is what the
  stick is called in the inventory, and null for a stick that is not in it: sticks send no names.
- `POST /fleet/link` with `{"tickets":["L1.…"],"share":true}`: links up to 20 sticks. `results` has
  one line a ticket, and `ok` is true only when all were taken. A ticket sent again by the person it
  linked is taken again, links nothing new, and can turn sharing off but not on. `error` says why one
  was refused: `bad`, `old`, `used`, `taken` (linked to
  somebody else), `key` (known under another key: the dashboard asks about it) or `full` (100 sticks).
- `POST /fleet/share` with `{"id":"…","share":false}` and `POST /fleet/unlink` with `{"id":"…"}`.
- `POST /fleet/forget-me`: unlinks everything and removes the person. Deleting an account asks this
  first.

`ACCOUNTS_URL` and `ACCOUNTS_KEY` in [`wrangler.toml`](wrangler.toml) say which accounts service
checks the sign-in. `LINK_ORIGINS` (comma-separated) lets other pages ask, for a test copy.

## Trying it on a computer

```sh
node fleet/test/worker.test.mjs        # the server's checks, on a database in memory
node fleet/test/links.test.mjs         # the same for linked sticks
node fleet/test/wear.test.mjs          # how wear and lifespan are worked out
firmware/test/fleet/run.sh             # the stick's checks, then one check-in signed by the
                                       # stick's own code and accepted by the server's
node fleet/tools/dev.mjs --evening     # the page at http://localhost:8790 with made-up sticks
# it also answers /fleet/mine, /fleet/link ... for made-up people: Authorization: Bearer dev.robin.x
node fleet/tools/dev.mjs --empty       # the page as on day one: an inventory, no check-ins yet
node fleet/tools/dev.mjs --inventory path/to/inventory.json    # the same, with your own inventory
```

Node 22 or later; nothing to install.

Add `?demo` to the page's address, here or live, to see it with 1,000 made-up sticks from 700
owners over a year. That fleet is built in the browser by [`public/demo.js`](public/demo.js): it
reads nothing from the server and nothing can be saved in it.

## Firmware health

Every check-in adds to its firmware version's day in the `fwdays` table: the powered time since the
stick's last check-in, how much of it passed without a restart nobody asked for, the restarts by
cause, and the lowest free memory. The page turns the time looked at into one line a version:

- **Crash-free** is the share of powered hours that passed without a crash or a restart with no
  known cause. A check-in covers half an hour, so one crash takes half an hour out of it. A power
  dip is counted beside it and not against it: that is the supply or the cable, not the firmware.
- **Healthy** is 99.5% or better, **Watch** 98% or better, **Unsteady** below that. Under a day of
  powered hours it is too early to say.
- A stick that tried a version and went back to the one before by itself says so in its next
  check-in. The version it left gets the mark, since a version that does not stay up never checks
  in itself. Any such stick makes the version a Watch; one in twenty makes it "Did not stay up".

The powered time between two check-ins goes to the version that reports, also across an update.
A database that took check-ins before it had this table gets its days from
[`tools/fwdays-from-checkins.sql`](tools/fwdays-from-checkins.sql), once.

## Wear

Every stick counts its powered and lit hours. From firmware 0.9.52 it also counts how brightly it was
lit, in which colors and on which part of the strip
([how](../docs/interface.md#the-logbook-and-check-ins)). The server keeps one line a stick a day of it
in the `wear` table. These counts are measured, except that brightness is worked out from the colors
sent to the strip.

The lifespan is an estimate ([`public/wear.js`](public/wear.js)): the lit hours against 50,000, at the
pace of the time looked at. 50,000 hours is what a
[strip maker](https://www.btf-lighting.com/products/ws2812b-eco-led-pixel-strip) prints, without saying
at what brightness or warmth. The [WS2812B data sheet](https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/8880/WS2812B.pdf)
gives no lifetime. So the page counts every lit hour in full, however dim, and never says more than
"20+ years". It cannot foresee a single bad LED or solder joint.

## Alerts on the phone

When a check-in tells of trouble on a stick its owner has confirmed, the worker posts a note to
[ntfy](https://ntfy.sh), which shows it on the owner's phone:

| What happened | How urgent |
|---|---|
| The stick restarted by itself (a crash, or no known cause) | high |
| It tried a new version and went back to the old one | high |
| Something else checks in as this stick, with another key | high |
| Its power dipped (a brownout) | normal |
| Its free memory fell under 20 KB | normal |
| A stick nobody has listed checked in for the first time | normal |

One stick and one kind of trouble raise at most one note in six hours. A note the phone service did
not take is sent with a later check-in, for up to half a day, and says that it is late. There is no
note for a stick that goes quiet: a stick that is unplugged is not in trouble.

The notes go to a topic, which is a name only its owner knows:

```sh
npx wrangler secret put NTFY_TOPIC    # the topic the phone is subscribed to
```

Without it nothing is sent; the page's Alerts card still lists what would have been. The card's
"Send a test" posts one note. `NTFY_URL` (a var) points at another ntfy server than ntfy.sh.

ntfy.sh is a public service and a topic is as private as its name is hard to guess. So a note
says which stick by its number, or by the last four characters of its id when it has none, and
what happened. It never carries a stick's name, its owner, a place, or anything else a person
wrote. Tapping a note opens that stick on the dashboard, behind Cloudflare Access as ever.

## What the page asks the server

All of it needs Cloudflare Access's pass and answers with numbers, not sentences.

- `GET /api/fleet?from=<seconds>`: every stick with its latest state, plus its counters as they
  stood at `from` (`then_...`) and one stretch of the same length earlier (`before_...`), so the
  page can say what each stick did in the time looked at and in the time before. One answer for the
  whole fleet, as columns and rows: about 300 KB for 1,000 sticks. With it come `versions` (each
  firmware version over that time, from the days of UTC that touch it) and `alerts` (the last 30
  notes, and whether a phone is set up).
- `POST /api/alerts/test`: one note to the phone, to see that it arrives.
- `GET /api/series?from=&to=`: the whole fleet hour by hour, and the sums of the stretch just
  before. This reads the `hours` table, which every check-in adds to, so a year of history is
  8,760 short rows however many sticks there are.
- `GET /api/stick/<id>?from=&tz=`: one stick's single check-ins for the last 31 days of the time
  asked for, one line a day further back, and its story.

## Putting it live

From this folder, with a Cloudflare login that holds sticks.party:

```sh
npx wrangler d1 create sticks-fleet                               # once; put the id in wrangler.toml
npx wrangler d1 execute sticks-fleet --remote --file schema.sql   # safe to run again
npx wrangler deploy
```

A database that took check-ins before it had the `hours` table gets its hours from
[`tools/hours-from-checkins.sql`](tools/hours-from-checkins.sql), once.

Then, in Cloudflare Zero Trust, add an Access application for `dashboard.sticks.party` (and any name in `OLD_HOSTS`) that lets in
only its owner, and give the worker the team name and the application's audience tag:

```sh
npx wrangler secret put ACCESS_TEAM   # the name in front of .cloudflareaccess.com
npx wrangler secret put ACCESS_AUD    # the application's Audience (AUD) tag
```

They stay on the worker across deploys. Until both are set the page and its data stay shut;
check-ins work either way.

[`tools/inventory-sql.mjs`](tools/inventory-sql.mjs) loads an inventory file into the database.
With `--names` it leaves what was typed on the page alone: it renews numbers and names, and adds what
is missing.
[`tools/fake-stick.mjs`](tools/fake-stick.mjs) sends a check-in from a pretend stick, to try the
live address without a real one.

## Limits worth knowing

- A stick's first check-in decides its key. Someone who knew a stick's id before it ever checked
  in could claim it first; the real stick would then be refused and flagged on the page, where its
  owner can put it right. Sticks nobody has confirmed are capped at 50 and held to one check-in
  every 20 minutes.
- When a known stick turns up with a different key, the page asks whether the stick was wiped.
  Saying yes accepts the key that asked last, so say it only for a stick that really was wiped,
  soon after. A stick shows its own key at `GET /api/fleet` on the home network, to compare.
- Someone on the network path can hold a check-in back and deliver it later, as long as no newer
  one has arrived. It still tells the truth, late. They can also read the server's short answer or
  change it. That can make a stick check in less often, or start or stop sharing until the next answer
  that arrives unchanged. The server still keeps nothing its owner did not allow.
- The town comes from the internet connection, so it is the home's, give or take a neighbouring
  town, and wrong behind a VPN. A stick is said to have moved only when the new town is 60 km away.
- The page is as current as the last check-in: half an hour apart by default (`NEXT_S`).
- An alert comes with a check-in, so up to half an hour after the fact, and only from a stick that
  is back on Wi-Fi: a stick that crashes and stays down says so when it next comes up.
- Everything runs on Cloudflare's free plan. A flood of requests could use up the day's allowance;
  the sticks simply try again later.

## How far it goes

A check-in is one request and five rows written (the stick, the check-in, its hour, its firmware
version's day, its wear that day). A stick
that is on around the clock checks in 48 times a day.

- The free plan allows 100,000 requests and 100,000 written rows a day. That is about 410 sticks
  left on all day, or a few thousand that are on for an evening. Past the day's allowance the
  database refuses writes until midnight UTC, so check-ins are lost, not queued.
- The paid plan (5 dollars a month when this was written, December 2026) includes 10 million
  requests and 50 million written rows a month: about 5,000 sticks left on all day.
- Single check-ins are kept for `KEEP_DAYS`; a stick on all day adds about 2 MB a year. The hourly
  totals stay for good and stay small.
- The cap of 50 sticks nobody has confirmed suits one person's fleet. Linked sticks do not
  count towards it.

## The launch page

`/launch.html` shows visits to sticks.party, the short links (`sticks.party/go/<place>`), taps on the
site's App Store button, app downloads and new accounts, day by day (`go.js`). The links and taps need nothing more than the two
`go_` tables at the end of `schema.sql`. Visits need the secrets `CF_ACCOUNT` and `CF_ANALYTICS_TOKEN` (Account Analytics: Read) and
`COUNT_SINCE`; accounts need `accounts-count.sql` run in the accounts database and the secret
`ACCOUNTS_COUNT_KEY`. App downloads need
`APPLE_KEY`, `APPLE_KEY_ID`, `APPLE_ISSUER` and `APPLE_VENDOR` (`apple.js`). Without them those parts say they need a key. Checks: `node fleet/test/go.test.mjs`.
