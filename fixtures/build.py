#!/usr/bin/env python3
"""Writes the fixture definitions for the sticks' desk mode, both fixture modes, from one table:

  ofl/sticks/stick.json         Open Fixture Library
  gdtf/Sticks@Stick@v1.gdtf     GDTF 1.2 (a zip holding description.xml), for grandMA3 and other
                                GDTF consoles; grandMA2 takes it through MA's GDTF converter
  qlcplus/Sticks-Stick.qxf      QLC+
  channels.md                   every channel and every effect value, for people

The effect numbers come from firmware/src/dmxpacket.cpp, the names from firmware/src/effects.h and
each effect's facts (colour, loop length, audio) from effects.json, which firmware/test/loops/run.sh
--json writes. Run after adding an effect:

  firmware/test/loops/run.sh --json fixtures/effects.json
  python3 fixtures/build.py           write the files
  python3 fixtures/build.py --check   fail if the files are not up to date

The two modes are published as "Standard v1" and "Extended v1" and never change. The one change
allowed is giving an unassigned effect value an effect (then raise REVISION).
"""
import io
import json
import re
import sys
import zipfile
from pathlib import Path
from xml.sax.saxutils import escape, quoteattr

HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "firmware" / "src"
DATE = "2026-11-29"
REVISION = 1                     # raise when an effect is added to an unassigned value
FIRMWARE = "0.9.44"
FIXTURE_UUID = "6B3F1D52-0C8E-4F0E-9A51-5D1F2C7A9E10"   # fixed, so the GDTF file keeps its identity

PALETTE = [("Pink", (1.0, 0.08, 0.5)), ("Yellow", (1.0, 0.78, 0.02)), ("Cyan", (0.0, 0.75, 1.0)),
           ("Lime", (0.45, 1.0, 0.06)), ("Orange", (1.0, 0.38, 0.0)), ("Violet", (0.55, 0.18, 1.0))]


def hexcolor(rgb):
    return "#" + "".join(f"{round(v * 255):02x}" for v in rgb)


def effects():
    """[(number, id, name, facts)] in number order."""
    table = re.search(r"const Numbered EFFECTS\[\] = \{(.*?)\};", (SRC / "dmxpacket.cpp").read_text(), re.S).group(1)
    numbered = [(int(n), i) for n, i in re.findall(r'\{(\d+),\s*"([a-z]+)"\}', table)]
    names = dict(re.findall(r'^\s*\{"([a-z]+)",\s*"([^"]+)"', (SRC / "effects.h").read_text(), re.M))
    facts = json.loads((HERE / "effects.json").read_text())["effects"]
    out = []
    for n, i in numbered:
        if i not in names: sys.exit(f"{i} is numbered in dmxpacket.cpp but not in effects.h")
        if i not in facts: sys.exit(f"{i} has no facts in effects.json: run firmware/test/loops/run.sh --json fixtures/effects.json")
        out.append((n, i, names[i], facts[i]))
    return out


def effect_note(f):
    parts = ["red, green and blue" if f["usesColour"] else "its own colours"]
    if f["audio"]: parts.append("follows the music: needs audio reactive on in the app")
    else: parts.append(f"loops every {f['loopSeconds']:g} s at rate 128" if f["loopSeconds"] else "never repeats")
    return "; ".join(parts)


# Each channel: (name, kind, bits, [(from, to, kind, label, extra)])
def channels():
    fx = effects()
    last = fx[-1][0]
    effect = [(0, 0, "solid", "Solid", {"note": "plain colour from red, green and blue"})]
    for n, i, name, f in fx:
        effect.append((n, n, "effect", name, {"id": i, "note": effect_note(f)}))
    effect.append((last + 1, 255, "solid", "Solid (no effect yet)", {"note": "kept for future effects; plays Solid until then"}))
    palette = [(0, 15, "rgb", "Red, green and blue", {})]
    for k, (name, rgb) in enumerate(PALETTE):
        palette.append((16 + 16 * k, 31 + 16 * k, "preset", name, {"hex": hexcolor(rgb)}))
    palette += [(112, 127, "auto", "Auto: the party colours in turn", {}), (128, 255, "rgb", "Red, green and blue (kept for later)", {})]
    standard = [
        ("Dimmer", "dimmer", 16, [(0, 65535, "dimmer", "Off to full", {})]),
        ("Red", "red", 16, [(0, 65535, "red", "Red", {})]),
        ("Green", "green", 16, [(0, 65535, "green", "Green", {})]),
        ("Blue", "blue", 16, [(0, 65535, "blue", "Blue", {})]),
        ("Strobe", "strobe", 8, [(0, 7, "open", "Open", {}), (8, 255, "strobe", "1 to 10 flashes a second", {})]),
        ("Effect", "effect", 8, effect),
        ("Effect rate", "rate", 8, [(0, 0, "stop", "Stopped", {}), (1, 128, "rate", "A tenth of normal speed to normal speed", {}),
                                    (129, 255, "rate", "Normal speed to two and a half times", {})]),
    ]
    extended = standard + [
        ("Palette", "palette", 8, palette),
        ("Clock", "clock", 8, [(0, 127, "shared", "Shared: in step with the other sticks", {}),
                              (128, 255, "own", "Own: this stick runs on its own time", {})]),
    ]
    return {"Standard v1": standard, "Extended v1": extended}


def footprint(chans):
    return sum(2 if bits == 16 else 1 for _, _, bits, _ in chans)


# ---------------------------------------------------------------- Open Fixture Library

def ofl_cap(lo, hi, kind, label, extra):
    c = {"dmxRange": [lo, hi]}
    if kind == "dimmer": c.update(type="Intensity")
    elif kind in ("red", "green", "blue"): c.update(type="ColorIntensity", color=kind.capitalize())
    elif kind == "open": c.update(type="ShutterStrobe", shutterEffect="Open")
    elif kind == "strobe": c.update(type="ShutterStrobe", shutterEffect="Strobe", speedStart="1Hz", speedEnd="10Hz")
    elif kind == "solid": c.update(type="Effect", effectName="Solid", comment=extra["note"] if lo else "Plain colour from red, green and blue")
    elif kind == "effect": c.update(type="Effect", effectName=label, comment=extra["note"])
    elif kind == "stop": c.update(type="EffectSpeed", speed="stop")
    elif kind == "rate": c.update(type="EffectSpeed", speedStart="4%" if lo == 1 else "40%", speedEnd="40%" if lo == 1 else "100%", comment=label)
    elif kind == "preset": c.update(type="ColorPreset", comment=label, colors=[extra["hex"]])
    elif kind == "auto": c.update(type="Effect", effectName="Colour cycle", comment=label)
    else: c.update(type="Generic", comment=label)
    return c


def ofl():
    available, modes = {}, []
    for mode, chans in channels().items():
        names = []
        for name, kind, bits, ranges in chans:
            names.append(name)
            if bits == 16: names.append(f"{name} fine")
            if name in available: continue
            caps = [ofl_cap(*r) for r in ranges]
            # a channel with one capability covers its whole range: the library's schema allows no dmxRange there
            ch = {"capability": {k: v for k, v in caps[0].items() if k != "dmxRange"}} if len(caps) == 1 else {"capabilities": caps}
            if bits == 16: ch = {"fineChannelAliases": [f"{name} fine"], **ch}
            if kind == "dimmer": ch = {"defaultValue": 0, **ch}
            available[name] = ch
        modes.append({"name": mode, "shortName": f"{footprint(chans)}ch", "channels": names})
    return {
        "$schema": "https://raw.githubusercontent.com/OpenLightingProject/open-fixture-library/master/schemas/fixture.json",
        "name": "Stick",
        "categories": ["Pixel Bar", "Effect"],
        "meta": {"authors": ["Sticks!"], "createDate": DATE, "lastModifyDate": DATE},
        "comment": "An LED stick that plays its own effects, controlled over Wi-Fi by Art-Net or sACN; there is no DMX connector. "
                   "Set the stick to Desk mode in the Sticks! app: it is then dark until the desk sends and holds the last look "
                   "if the signal is lost (the strobe stops). Effect values never change; unassigned values play Solid.",
        "links": {"manual": ["https://github.com/cristiandominguezrl/sticks-/blob/main/docs/interface.md#lighting-desks"],
                  "productPage": ["https://sticks.party"]},
        "physical": {"bulb": {"type": "LED"}},   # no DMXconnector: there is none, and the schema has no value for that
        "availableChannels": available,
        "modes": modes,
    }


# ---------------------------------------------------------------- QLC+

QLC = {"dimmer": ("IntensityMasterDimmer", None), "red": ("IntensityRed", None), "green": ("IntensityGreen", None), "blue": ("IntensityBlue", None),
       "strobe": (None, "Shutter"), "effect": (None, "Effect"), "rate": (None, "Speed"), "palette": (None, "Colour"), "clock": (None, "Maintenance")}


def qxf():
    out = ['<?xml version="1.0" encoding="UTF-8"?>', "<!DOCTYPE FixtureDefinition>",
           '<FixtureDefinition xmlns="http://www.qlcplus.org/FixtureDefinition">',
           " <Creator>", "  <Name>Sticks! fixtures/build.py</Name>", "  <Version>4.13.1</Version>", "  <Author>Sticks!</Author>", " </Creator>",
           " <Manufacturer>Sticks!</Manufacturer>", " <Model>Stick</Model>", " <Type>LED Bar (Beams)</Type>"]
    done = set()
    for chans in channels().values():
        for name, kind, bits, ranges in chans:
            if name in done: continue
            done.add(name)
            preset, group = QLC[kind]
            if preset:
                out.append(f' <Channel Name={quoteattr(name)} Preset="{preset}"/>')
                out.append(f' <Channel Name={quoteattr(name + " fine")} Preset="{preset}Fine"/>')
                continue
            out.append(f" <Channel Name={quoteattr(name)}>")
            out.append(f'  <Group Byte="0">{group}</Group>')
            for lo, hi, k, label, extra in ranges:
                res = ""
                if k == "preset": res = f' Preset="ColorMacro" Res1="{extra["hex"]}"'
                elif k == "open": res = ' Preset="ShutterOpen"'
                elif k == "strobe": res = ' Preset="StrobeFreqRange" Res1="1" Res2="10"'
                text = label if k not in ("effect",) else f"{label} ({extra['note']})"
                out.append(f'  <Capability Min="{lo}" Max="{hi}"{res}>{escape(text)}</Capability>')
            out.append(" </Channel>")
    for mode, chans in channels().items():
        out.append(f" <Mode Name={quoteattr(mode)}>")
        out += ["  <Physical>", '   <Bulb Type="LED" Lumens="0" ColourTemperature="0"/>', '   <Dimensions Weight="0" Width="0" Height="0" Depth="0"/>',
                '   <Lens Name="Other" DegreesMin="0" DegreesMax="0"/>', '   <Focus Type="Fixed" PanMax="0" TiltMax="0"/>',
                '   <Technical PowerConsumption="0" DmxConnector="Other"/>', "  </Physical>"]
        n = 0
        for name, kind, bits, _ in chans:
            out.append(f'  <Channel Number="{n}">{escape(name)}</Channel>'); n += 1
            if bits == 16: out.append(f'  <Channel Number="{n}">{escape(name)} fine</Channel>'); n += 1
        out.append(" </Mode>")
    out.append("</FixtureDefinition>")
    return "\n".join(out) + "\n"


# ---------------------------------------------------------------- GDTF 1.2

ATTR = {  # kind: (attribute, feature group, feature, physical unit, pretty)
    "dimmer": ("Dimmer", "Dimmer", "Dimmer", "LuminousIntensity", "Dim"),
    "red": ("ColorAdd_R", "Color", "RGB", "ColorComponent", "R"),
    "green": ("ColorAdd_G", "Color", "RGB", "ColorComponent", "G"),
    "blue": ("ColorAdd_B", "Color", "RGB", "ColorComponent", "B"),
    "strobe": ("Shutter1", "Beam", "Beam", "None", "Sh1"),
    "effect": ("Effects1", "Beam", "Effects", "None", "Effects1"),
    "rate": ("Effects1Rate", "Beam", "Effects", "None", "Effects1 rate"),
    "palette": ("ColorMacro1", "Color", "Color", "None", "Color macro1"),
    "clock": ("Function", "Control", "Control", "None", "Function"),
}


def gdtf_xml():
    modes = channels()
    used = {kind for chans in modes.values() for _, kind, _, _ in chans}
    groups = {}
    for kind in used: groups.setdefault(ATTR[kind][1], set()).add(ATTR[kind][2])
    attrs = [f'        <Attribute Name="{ATTR[k][0]}" Pretty="{ATTR[k][4]}" Feature="{ATTR[k][1]}.{ATTR[k][2]}" PhysicalUnit="{ATTR[k][3]}"/>'
             for k in ["dimmer", "red", "green", "blue", "strobe", "effect", "rate", "palette", "clock"] if k in used]
    attrs.append('        <Attribute Name="Shutter1Strobe" Pretty="Strobe1" MainAttribute="Shutter1" Feature="Beam.Beam" PhysicalUnit="Frequency"/>')
    fg = []
    for g, feats in sorted(groups.items()):
        fg.append(f'        <FeatureGroup Name="{g}" Pretty="{g}">')
        fg += [f'          <Feature Name="{f}"/>' for f in sorted(feats)]
        fg.append("        </FeatureGroup>")

    def channel_xml(offset, name, kind, bits, ranges):
        attr = ATTR[kind][0]
        b = 2 if bits == 16 else 1
        off = f"{offset},{offset + 1}" if b == 2 else f"{offset}"
        fns = []
        if kind == "strobe":
            fns.append('              <ChannelFunction Name="Open" Attribute="Shutter1" DMXFrom="0/1" Default="0/1" PhysicalFrom="0" PhysicalTo="0">\n'
                       '                <ChannelSet Name="Open" DMXFrom="0/1"/>\n              </ChannelFunction>')
            fns.append('              <ChannelFunction Name="Strobe" Attribute="Shutter1Strobe" DMXFrom="8/1" Default="8/1" PhysicalFrom="1" PhysicalTo="10"/>')
            initial = f"Body_{attr}.{attr}.Open"
        elif kind == "rate":
            fns.append('              <ChannelFunction Name="Stopped" Attribute="Effects1Rate" DMXFrom="0/1" Default="0/1" PhysicalFrom="0" PhysicalTo="0">\n'
                       '                <ChannelSet Name="Stopped" DMXFrom="0/1"/>\n              </ChannelFunction>')
            fns.append('              <ChannelFunction Name="Rate" Attribute="Effects1Rate" DMXFrom="1/1" Default="128/1" PhysicalFrom="0.1" PhysicalTo="2.5">\n'
                       '                <ChannelSet Name="Normal speed" DMXFrom="128/1"/>\n              </ChannelFunction>')
            initial = f"Body_{attr}.{attr}.Stopped"
        elif kind in ("dimmer", "red", "green", "blue"):
            fns.append(f'              <ChannelFunction Name="{name}" Attribute="{attr}" DMXFrom="0/2" Default="0/2" PhysicalFrom="0" PhysicalTo="1"/>')
            initial = f"Body_{attr}.{attr}.{name}"
        else:
            sets = "\n".join(f'                <ChannelSet Name={quoteattr(label if k != "effect" else f"{lo} {label}")} DMXFrom="{lo}/1"/>'
                             for lo, hi, k, label, extra in ranges)
            fns.append(f'              <ChannelFunction Name="{name}" Attribute="{attr}" DMXFrom="0/1" Default="0/1" PhysicalFrom="0" PhysicalTo="1">\n{sets}\n              </ChannelFunction>')
            initial = f"Body_{attr}.{attr}.{name}"
        hl = ' Highlight="65535/2"' if kind == "dimmer" else ""
        return (f'          <DMXChannel DMXBreak="1" Offset="{off}" InitialFunction={quoteattr(initial)}{hl} Geometry="Body">\n'
                f'            <LogicalChannel Attribute="{attr}" Snap="No" Master="None" MibFade="0" DMXChangeTimeLimit="0">\n'
                + "\n".join(fns) + "\n            </LogicalChannel>\n          </DMXChannel>"), b

    mode_xml = []
    for mode, chans in modes.items():
        rows, at = [], 1
        for name, kind, bits, ranges in chans:
            x, b = channel_xml(at, name, kind, bits, ranges); rows.append(x); at += b
        mode_xml.append(f'      <DMXMode Name={quoteattr(mode)} Geometry="Body">\n        <DMXChannels>\n' + "\n".join(rows) +
                        "\n        </DMXChannels>\n        <Relations/>\n        <FTMacros/>\n      </DMXMode>")
    desc = ("An LED stick that plays its own effects, controlled over Wi-Fi by Art-Net or sACN. Put the stick in Desk mode in the "
            "Sticks! app. It is dark until the desk sends and holds the last look if the signal is lost; the strobe stops. "
            "Effect values never change; unassigned values play Solid.")
    return f'''<?xml version="1.0" encoding="UTF-8" standalone="no" ?>
<GDTF DataVersion="1.2">
  <FixtureType Name="Stick" ShortName="Stick" LongName="Sticks! Stick" Manufacturer="Sticks!" Description={quoteattr(desc)} FixtureTypeID="{FIXTURE_UUID}" Thumbnail="" RefFT="" CanHaveChildren="No">
    <AttributeDefinitions>
      <ActivationGroups/>
      <FeatureGroups>
{chr(10).join(fg)}
      </FeatureGroups>
      <Attributes>
{chr(10).join(attrs)}
      </Attributes>
    </AttributeDefinitions>
    <Wheels/>
    <PhysicalDescriptions/>
    <Models>
      <Model Name="Body" Length="0.03" Width="0.03" Height="1.22" PrimitiveType="Cylinder"/>
    </Models>
    <Geometries>
      <Beam Name="Body" Model="Body" Position="{{1,0,0,0}}{{0,1,0,0}}{{0,0,1,0}}{{0,0,0,1}}" LampType="LED" PowerConsumption="15" LuminousFlux="0" ColorTemperature="6000" BeamAngle="160" FieldAngle="160" BeamRadius="0.015" BeamType="Wash" ColorRenderingIndex="100"/>
    </Geometries>
    <DMXModes>
{chr(10).join(mode_xml)}
    </DMXModes>
    <Revisions>
      <Revision Text="Standard v1 and Extended v1, revision {REVISION}, for firmware {FIRMWARE}" Date="{DATE}T00:00:00" UserID="0"/>
    </Revisions>
    <FTPresets/>
    <Protocols>
      <Art-Net/>
      <sACN/>
    </Protocols>
  </FixtureType>
</GDTF>
'''


def gdtf_zip(xml):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        info = zipfile.ZipInfo("description.xml", date_time=(2026, 11, 29, 0, 0, 0))
        info.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(info, xml)
    return buf.getvalue()


# ---------------------------------------------------------------- the sheet for people

def sheet():
    m = channels()
    out = ["# Stick: DMX channels", "",
           f"Written by `fixtures/build.py` from the firmware (revision {REVISION}, firmware {FIRMWARE}). Do not edit by hand.", "",
           "Put each stick in Desk mode in the Sticks! app and give it a universe and start address (by default stick n starts at "
           "(n - 1) × 16 + 1, so sticks 1 to 32 fit in universe 1; stick 33 starts again at 1). In Desk mode a stick is dark until the desk sends, and holds the last look if the signal is lost; the strobe "
           "stops. 16-bit channels send the coarse byte first.", ""]
    for mode, chans in m.items():
        out += [f"## {mode}, {footprint(chans)} channels", "", "| Channel | Function | Values |", "| --- | --- | --- |"]
        at = 1
        for name, kind, bits, ranges in chans:
            ch = f"{at}–{at + 1}" if bits == 16 else f"{at}"
            at += 2 if bits == 16 else 1
            if kind == "effect": vals = "See [Effects](#effects)"
            else: vals = "; ".join(f"{lo}–{hi} {label}" if lo != hi else f"{lo} {label}" for lo, hi, _, label, _ in ranges)
            out.append(f"| {ch} | {name}{' (16-bit)' if bits == 16 else ''} | {vals} |")
        out.append("")
    out += ["## Effects", "", "The value is the effect's number. Numbers never change and are never reused; values with no effect yet play Solid.", "",
            "| Value | Effect | Colour | Loop at rate 128 | Note |", "| --- | --- | --- | --- | --- |", "| 0 | Solid | red, green and blue | still | |"]
    for n, i, name, f in effects():
        loop = "follows the music" if f["audio"] else f"{f['loopSeconds']:g} s" if f["loopSeconds"] else "never repeats"
        note = "needs audio reactive on in the app" if f["audio"] else ("sharp by design" if f["sharp"] else "")
        out.append(f"| {n} | {name} | {'red, green and blue' if f['usesColour'] else 'its own'} | {loop} | {note} |")
    out.append(f"| {effects()[-1][0] + 1}–255 | Solid | red, green and blue | still | no effect yet |")
    return "\n".join(out) + "\n"


def main():
    xml = gdtf_xml()
    files = {
        HERE / "ofl" / "sticks" / "stick.json": (json.dumps(ofl(), indent=2, ensure_ascii=False) + "\n").encode(),
        HERE / "ofl" / "manufacturers.json": (json.dumps({"$schema": "https://raw.githubusercontent.com/OpenLightingProject/open-fixture-library/master/schemas/manufacturers.json",
                                                           "sticks": {"name": "Sticks!", "website": "https://sticks.party"}}, indent=2) + "\n").encode(),
        HERE / "qlcplus" / "Sticks-Stick.qxf": qxf().encode(),
        HERE / "gdtf" / "description.xml": xml.encode(),
        HERE / "gdtf" / "Sticks@Stick@v1.gdtf": gdtf_zip(xml),
        HERE / "channels.md": sheet().encode(),
    }
    old = HERE / "gdtf" / "Sticks@Stick@10ch.gdtf"
    check = "--check" in sys.argv
    stale = [str(p.relative_to(HERE)) for p, d in files.items() if not p.exists() or p.read_bytes() != d]
    if check:
        if stale or old.exists(): sys.exit("out of date, run fixtures/build.py: " + ", ".join(stale + ([str(old.relative_to(HERE))] if old.exists() else [])))
        print("fixtures up to date"); return
    for p, d in files.items():
        p.parent.mkdir(parents=True, exist_ok=True); p.write_bytes(d)
    if old.exists(): old.unlink()
    print("wrote " + ", ".join(str(p.relative_to(HERE)) for p in files))


if __name__ == "__main__":
    main()
