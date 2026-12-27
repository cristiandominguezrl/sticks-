# Page style

The rules every page in this repository follows, so a page added later looks like the rest.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="interface.md">Interface</a>
</p>

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>

## The rules

1. A page opens with an H1 that is the plain name of the section, one sentence saying what the
   section is, then the row of links.
2. Headings are plain labels that say what is underneath. No slogans. The root page keeps the
   three phrases it already has.
3. Writing is short, factual and plain, for a person who has not built electronics before. No
   marketing tone, no emoji. The only badges are the Checks badge and Apple's App Store badge,
   both on the root page.
4. Anything not tested or not decided is said plainly, in those words.
5. Pictures are SVG drawn like the art in `docs/images/`, real screenshots of the app, or
   computer renders of the print files, said to be renders. They must read on both the light
   and the dark GitHub theme.
6. Tables are for lists of things with the same fields. Everything else is short paragraphs or
   short lists.
7. No personal details: no email addresses, no paths from someone's computer, no account names.
8. A page ends with the strip divider and nothing after it.

## Opening

The row of links has the same five entries in the same order on every page: Sticks!, App,
Firmware, Hardware, Interface. The page you are on is bold text, not a link. Paths are relative
to the page, so they change with the folder it is in.

From a page one folder down, such as `app/README.md`:

```html
# Control app

One sentence saying what this section is.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <b>App</b>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <a href="../hardware/">Hardware</a>
  &nbsp;·&nbsp; <a href="../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>
```

The root page has the banner in place of the H1.

## Headings

- One H1 per page. Sections are H2. Use H3 only inside a long section.
- A heading names its contents: "Parts", "Files", "Try it without sticks", "Not settled yet".
- Sentence case. No full stop, no colon, no question, no exclamation mark.
- A section about what is unfinished is called "Where this stands", "Known gaps" or
  "Not settled yet".

## Wording

- Short sentences. Say what a thing is before what it is called: "the small controller board
  (an Adafruit Sparkle Motion Mini)".
- "Not yet tried on a board", "not decided", "to come". Do not soften these or leave them out.
- The project is written "Sticks!". The address is written `http://sticks.local`.
- Words shown in the app are written as the app spells them: "Color", "Sync", "Flash".

## Commands and code

Commands go in a fenced block marked `sh`, one command per line, no `$` in front. Say what is
needed first ("Needs Node 18 or newer") and what happens after ("Then open ...").

````markdown
```sh
cd app
npm start
```
````

File names, folder names, flags, addresses and anything typed are in backticks: `app/web/`,
`--port 8794`, `http://sticks.local`.

## Tables

Left-aligned columns, a header row, no bold inside cells unless it is the name of the thing in a
picture row. A list of files is always `File | Contents` with one line per file.

```markdown
| File | Contents |
| --- | --- |
| `index.html` | Markup for the screens |
```

## Pictures

All pictures are embedded with `<img>`, never with `![]()`, so the width is fixed. Every picture
has `alt` text that says what it shows; the divider has `alt=""`.

| Picture | Markup | Width |
| --- | --- | --- |
| Banner, divider, wide drawing | `<p align="center"><img src="..." alt="..." width="100%"></p>` | `100%` |
| App screenshot | up to three in one centred `<p>`, with `&nbsp;` between | `250` |
| Small drawing in a table cell | `<img src="..." alt="..." width="120">`, only in a table of three columns or fewer: GitHub shrinks pictures in wider tables | `120` |
| Status slip | `<img src="..." alt="..." height="26">` | `height="26"` |
| Moving picture of an effect | `<img src="..." alt="..." width="113">`, in the first column of a three-column table or in a centred row of up to six | `113` |

Screenshots are taken from the simulated sticks (see [`app/README.md`](../app/README.md)) with
the browser set to a phone, 375 by 812, and saved as JPEG, 600 by 1299 pixels, quality 84. They
live in `docs/images/app/`. Drawings live in `docs/images/` and in one folder per section:
`docs/images/firmware/`. Moving pictures of the effects live in `docs/images/effects/`; they are
drawn by the app's own effect code, six sticks to a picture, and saved as GIF.

### Drawing style

A drawing brings its own dark card, so it looks the same on both themes: a rounded rectangle
filled `#08080a` behind everything. Small pieces with no card (the slips, the divider) use solid
colours only. A render of a stick sits on the same dark card.

| Use | Colour |
| --- | --- |
| Card background (Night) | `#08080a` |
| Panels on a card | `#1c1c1e` |
| Hairlines, unlit strip | `#2c2c30` |
| Lines and main text (Ink) | `#f4f4f6` |
| Secondary text (Grey) | `#a6a6ae` |
| Text on yellow | `#08080a` |
| Sticks Yellow | `#ffd60a` |
| Light pink | `#ff2d95` |
| Light orange | `#ff7a00` |
| Light lime | `#7dff1a` |
| Light cyan | `#00c8ff` |
| Light violet | `#9b4dff` |

- There is one yellow. It is the logo, a label, or whatever is switched on.
- The five light colours are for LEDs: a lit strip, an effect, a stick that is on. New drawings
  do not use them for labels, arrows or buttons. Some older drawings still do.
- Rainbow, in this order: pink, yellow, lime, cyan, violet, pink.
- Lines: `1.6` for detail, `2` for outlines, round ends and joins.
- Type: the system font, weight 900, slightly tight letter spacing.
  `-apple-system, BlinkMacSystemFont, 'SF Pro Display', 'Helvetica Neue', Helvetica, Arial, sans-serif`
- No web fonts, no scripts, no outside files. Movement is CSS inside the SVG and stops under
  `prefers-reduced-motion`.
- Check each new picture on a white page and on a dark one before adding it.

## Logo

The banner on the root page is `docs/images/banner.svg`. It moves: the logo's letters drop in,
ten sticks run a rainbow, the "Fun for parties!" tape slides and the lit ! with its face hops in.
The banners for Composer and Home Assistant, both coming soon, are in the same style. All three
are drawn by one script from the brand kit's artwork, so change the script, not the SVG.

- Use the kit's logo. Do not redraw the logo, retype it in a font, tilt it, outline it or put a
  glow, a gradient or a texture on it.
- The yellow logo needs black behind it. On a light background use the black logo.
- Stick numbers have two digits where a page gives a stick a number of its own: Stick 01.
  Words shown in the app stay as the app spells them.

```html
<a href="https://sticks.party"><img src="docs/images/banner.svg" alt="Sticks! Let Sticks! light up your dark. Fun for parties!" width="100%"></a>
```

## App Store badge

Apple's own badge, once on the root page, linked to the app's page on the App Store.

- Load it from `https://sticks.party/brand/app-store-badge.svg`. Do not add a copy to this
  repository: the badge is Apple's and cannot be under the MIT licence.
- Show it 48 pixels high and centred on its own line, with nothing beside it. Do not recolour,
  tilt, animate or redraw it.
- Keep Apple's credit line at the end of the Licence section.
- Apple's rules are in its
  [marketing guidelines](https://developer.apple.com/app-store/marketing/guidelines/).

```html
<p align="center"><a href="https://apps.apple.com/us/app/sticks-party/id6851363504"><img src="https://sticks.party/brand/app-store-badge.svg" alt="Download on the App Store" height="48"></a></p>
```

## Status slips

Used in the table on the root page, in the first column, one per row. A slip is yellow, black or
grey, never a light colour.

| Slip | File | Means |
| --- | --- | --- |
| <img src="images/slip-working.svg" alt="Working" height="26"> | `docs/images/slip-working.svg` | It runs and has been used as intended |
| <img src="images/slip-written.svg" alt="Written" height="26"> | `docs/images/slip-written.svg` | Written down or written as code, not yet proven on real sticks |
| <img src="images/slip-building.svg" alt="In progress" height="26"> | `docs/images/slip-building.svg` | Partly there, being worked on now |
| <img src="images/slip-soon.svg" alt="Coming soon" height="26"> | `docs/images/slip-soon.svg` | Not started |

## Closing

The last line of every page is the divider. Nothing comes after it.

```html
<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>
```

The same divider sits under the row of links, and may separate large sections on a long page.

## Page skeleton

Copy this, then change the paths to suit the folder the page is in.

````markdown
# Name of the section

One sentence saying what this section is.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <b>Hardware</b>
  &nbsp;·&nbsp; <a href="../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>

## Where this stands

What works, what is written but not tested, what is not started.

## First plain label

<p align="center"><img src="../docs/images/firmware/example.svg" alt="What the picture shows" width="100%"></p>

A short paragraph.

| Thing | What it is for |
| --- | --- |
| `name` | One line |

```sh
a command
```

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>
````

<p align="center"><img src="images/strip.svg" alt="" width="100%"></p>
