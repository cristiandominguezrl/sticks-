# Fixture files

The stick as a lighting desk sees it, in two modes: **Standard v1** (11 channels) and **Extended
v1** (13 channels). Both are controlled over Wi-Fi by Art-Net or sACN. Every channel and every
effect value is listed in [`channels.md`](channels.md); how a stick behaves with a desk is in
[docs/interface.md](../docs/interface.md#lighting-desks).

| File | For |
| --- | --- |
| [`gdtf/Sticks@Stick@v1.gdtf`](gdtf/Sticks@Stick@v1.gdtf) | grandMA3 and other desks that read GDTF 1.2. grandMA2 takes it through MA's GDTF converter in the MA Fixture Share. [`gdtf/description.xml`](gdtf/description.xml) is the same file unpacked |
| [`ofl/sticks/stick.json`](ofl/sticks/stick.json) | The [Open Fixture Library](https://open-fixture-library.org). `ofl/manufacturers.json` holds the entry for its list of manufacturers |
| [`qlcplus/Sticks-Stick.qxf`](qlcplus/Sticks-Stick.qxf) | QLC+. Copy it into `~/Library/Application Support/QLC+/Fixtures` on a Mac, then restart QLC+ |
| [`channels.md`](channels.md) | People: every channel, every effect with its value, whether it uses the desk's colour and how long it loops |

All of them are written by [`build.py`](build.py) from the firmware: the effect numbers from
`firmware/src/dmxpacket.cpp`, the names from `firmware/src/effects.h`, and each effect's facts from
[`effects.json`](effects.json), which `firmware/test/loops/run.sh --json` measures. Run it from the repository's root after changing any of them.

## The rules for changing them

- A published mode never changes. New behaviour, such as pixel control, comes as a new mode.
- The one change allowed is giving an unassigned effect value an effect. Raise `REVISION` in
  `build.py`. A show written for an older file never used that value, so it is not affected.
- An effect number is never reused, even if the effect is taken out of the firmware. Its value
  then plays Solid.

After adding an effect:

```sh
firmware/test/loops/run.sh --json fixtures/effects.json
python3 fixtures/build.py
```

## Patching eight sticks in QLC+

1. In the Sticks! app, put the sticks in Desk mode. They keep their default addresses unless you
   set others.
2. Copy the `.qxf` file as above and restart QLC+.
3. Inputs/Outputs: give universe 1 an Art-Net or E1.31 output on the Wi-Fi the sticks use. Sending
   to each stick's own address (unicast) is steadier than broadcast or multicast.
4. Fixtures: add 8 of Sticks! / Stick, Standard v1, universe 1, address 1, with an address gap
   of 5. They land at 1, 17 … 113, where the sticks listen by default.
