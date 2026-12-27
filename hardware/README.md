# Hardware

The parts a stick is made of, what each one is for, and where to get it.

<p align="center">
  <a href="../">Sticks!</a>
  &nbsp;·&nbsp; <a href="../app/">App</a>
  &nbsp;·&nbsp; <a href="../firmware/">Firmware</a>
  &nbsp;·&nbsp; <b>Hardware</b>
  &nbsp;·&nbsp; <a href="../docs/interface.md">Interface</a>
</p>

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>

## Where this stands

A stick is a PVC pipe with an LED strip wound round it, a printed handle at the bottom and a
printed stand it lifts out of.

This page is the list of parts. It is not yet a build guide: wiring and step-by-step
instructions are to come. The same list, with a picture of every part, is on
[sticks.party](https://sticks.party/build/pvc-stick/).

<p align="center"><img src="images/pvc-stick-parts.png" alt="Three computer renders of the bottom of a PVC stick: standing in its stand with the strip lit, lifted out of the stand, and held on a bike rack by two clamps" width="100%"></p>

The pictures are computer renders of the print files, not photographs.

## Printed parts

The print files are STL downloads on [sticks.party/prints](https://sticks.party/prints/), with
the print time and the filament each part takes. They are not kept in this repository.

| Part | For one stick | What it does |
| --- | --- | --- |
| Handle | 1, in two halves | Clamps round the bottom of the pipe. It is what you hold, and its foot sits in the stand |
| Number badge | 1 | The stick's two-digit number and the logo, on the handle |
| Controller box | 1 | Holds the controller on the handle, with both buttons reachable |
| Cable clip | 2 | Keeps the cable against the pipe |
| Top cap | 1 | Closes the top of the pipe |
| Stand base | 1, with its cap and logo tile | The foot on the floor. A steel disc inside gives it weight |
| Stand column | 1 | The socket the handle drops into |
| Stand lock bolt | 1 | Slides into the column and locks the stick in the stand |
| Bike rack mount | Optional | Holds a stick upright on a bike rack |

The parts are printed in black, with the logo and the number in yellow.

## Bought parts

| Part | For one stick | What it does | Link |
| --- | --- | --- | --- |
| **Pipe.** PVC, 3/4 in Schedule 40 (26.8 mm across) | 1, cut to 5 ft (1.52 m) | The body of the stick. The LED strip is wound round it | Any hardware shop |
| **Black spray paint** | | For the pipe below the strip and at the top | Any hardware shop |
| **Controller.** Adafruit Sparkle Motion Mini with the green terminal block already fitted (product 6314): ESP32, built-in microphone, Boot and Reset buttons, USB-C | 1 | A small computer with Wi-Fi. It runs the firmware, serves the app and tells every LED what colour to show. It takes its power from the USB-C socket | [Adafruit](https://www.adafruit.com/product/6314) · [Adafruit's guide](https://learn.adafruit.com/adafruit-sparkle-motion-mini) |
| **LED strip.** WS2812B, 5 V, 60 LEDs per metre, IP30, black PCB | 2 reels of 5 m | The lights. Each LED on the strip can be set to its own colour. IP30 means it has no waterproof coating | Sold by many makers |
| **Power.** Anker 20 W USB-C charger with cable, sold as a 2-pack | 1 charger | Powers the controller and the strip from a wall socket | [Amazon](https://www.amazon.com/dp/B0C8HJCQTL) |
| **M4 × 16 socket head screws and M4 nuts** | 10 of each | 6 hold the handle together, 4 hold the stand together | |
| **Pan-head screws, No. 6 × 1/2 in** | 2 | Lock the handle to the pipe | |
| **Hex nut, 3/8-16** | 1 | A tripod thread in the foot of the handle | |
| **Steel disc** | 1 | The weight in the stand base | |
| **Neoprene strip, 1/16 in (1.6 mm)** | | Lines the handle where it grips the pipe | |

The same controller is sold without the terminal block as
[product 6160](https://www.adafruit.com/product/6160). It runs the same firmware, but you solder
the strip's wires to it, and the printed controller box is made for the board with the block.

## Once for the whole set

Up to 5 sticks need nothing else: one stick makes the Wi-Fi and the others join it
([No router](../docs/no-router.md)). More than 5 need a router.

The router is a [GL.iNet GL-MT300N-V2 "Mango"](https://www.gl-inet.com/products/gl-mt300n-v2/)
travel router. It makes the one Wi-Fi network that all the sticks and the phone join. It is
2.4 GHz, which is what the ESP32 uses.

## Tools used

Soldering iron and solder, a heat gun, and clear adhesive-lined heat-shrink tubing.

## Not settled yet

- A stick takes more than one reel, so two lengths of strip are
  soldered together. How that join is best made and protected is not written down yet.
- The strip starts 340 mm from the bottom of the pipe and is wound with no
  gaps to the top, which comes to about 600 LEDs. The real number is set per stick in the app,
  which can count them.
- A stick should also run from a USB-C power bank instead of the wall charger.
  A holder is being designed and none is published.
- The firmware dims the strip so the stick never draws more than its supply
  can give. The limit is 2600 mA for a stick of up to 600 LEDs and 3000 mA for a longer one
  (`firmware/src/model.h`). A 20 W charger gives up to 3 A at 5 V on one port. The draw is
  estimated by the firmware and has not been measured on a stick. A strip this long cannot be
  run at full white from USB.

## Licence

The parts list, 3D print files and guides are CC BY-SA 4.0, see
[`LICENSE.md`](LICENSE.md).

<p align="center"><img src="../docs/images/strip.svg" alt="" width="100%"></p>
