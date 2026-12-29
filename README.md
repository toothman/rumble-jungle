# Rumble Jungle: stream a turntable to anywhere (including Sonos) with an ESP32-P4

**English** · [Deutsch](README.de.md)

[![Build](https://github.com/toothman/rumble-jungle/actions/workflows/build.yml/badge.svg)](https://github.com/toothman/rumble-jungle/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)
[![ESP-IDF 5.5](https://img.shields.io/badge/ESP--IDF-5.5-red.svg)](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32p4/)
[![Home Assistant: MQTT discovery](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5.svg)](#home-assistant)
[![GitHub stars](https://img.shields.io/github/stars/toothman/rumble-jungle?style=social)](https://github.com/toothman/rumble-jungle/stargazers)

**Open-source firmware and hardware that turn a record player into a network radio stream for
Sonos, Home Assistant, VLC and other players.** No Raspberry Pi, no Sonos Port, no cloud: an
ESP32-P4 board, a PCM1808 ADC module and an Ethernet cable.

The ESP32-P4 captures the line-level signal of your turntable, runs it through a rumble filter
and a parametric equalizer, encodes it to AAC and serves it as an HTTP stream. Sonos speakers
start by themselves when the needle drops and stop when the record ends. A web UI and MQTT with
Home Assistant discovery give you control over everything.

**One input or two:** the basic build has one stereo input. Add a second ADC module if you
also want to connect, say, a cassette deck; the box then puts whichever source is playing on
air. See [One input or two](#one-input-or-two) for what changes.

<p align="center">
  <img src="docs/screenshot-mobile.png" alt="Rumble Jungle web UI on a phone, built with one input: live level meter, parametric equalizer and Sonos speaker selection for streaming vinyl to Sonos" width="100%">
</p>
<p align="center"><em>The web UI of a device with one input: Live, Sound and Connect page.</em></p>

```
Turntable (+ phono preamp) ---> PCM1808 A --+
                                            +--> ESP32-P4: rumble filter -> EQ -> AAC
Optional second source -------> PCM1808 B --+              |                    |
                                              Web UI (port 80)        HTTP stream (port 8000)
                                              MQTT -> Home Assistant  -> Sonos, VLC, ...
                                              Sonos remote control
```

**Contents:** [Features](#features) · [One input or two](#one-input-or-two) ·
[Why](#why-rumble-jungle) · [Hardware](#hardware) ·
[Wiring](#wiring) · [Perfboard and enclosure](#perfboard-and-enclosure) ·
[Build and flash](#build-and-flash) · [First start](#first-start) · [Web UI](#web-ui) ·
[Sonos](#for-sonos-users) · [Song recognition](#song-recognition) ·
[Home Assistant](#home-assistant) · [MQTT](#mqtt-topics) · [HTTP API](#http-api) ·
[FAQ](#faq) · [Troubleshooting](#troubleshooting)

> **Status:** built and running on a Waveshare ESP32-P4-ETH (chip rev. 3.2) with real PCM1808
> modules, both inputs tested: audio capture, Ethernet, web UI, AAC stream with several
> listeners, live bitrate changes, MQTT with Home Assistant discovery, factory reset, starting
> and stopping Sonos speakers (tested with Sonos software 98.1). Feedback and fixes welcome.

## Features

- **Made for Sonos.** Pick a speaker in the web UI once. From then on it starts when a record
  plays and stops when the record ends, without TuneIn, Home Assistant or the Sonos app.
- **Knows when a record is playing.** Signal detection tells the web UI, MQTT and Home
  Assistant whether music is playing.
- **Names the song, if you want.** Song recognition shows title, artist and cover of the song
  that is playing: in the web UI, in Home Assistant and as the title of the stream. It is off
  until you switch it on, see [Song recognition](#song-recognition).
- **A second input if you want one.** With two ADC modules, *Auto* puts whichever input is
  playing on air. You can also fix the source to A or B, or mix both. Switching cross-fades
  without clicks.
- **Sound shaping.** 4th-order rumble filter, 5-band parametric EQ with a live response curve,
  input trim, output gain, auto headroom and a soft limiter.
- **Web UI.** Phone-friendly single page app on port 80: live meters, equalizer, inputs,
  MQTT, network, firmware update. It is embedded in the firmware and needs no internet.
- **Home Assistant out of the box.** MQTT discovery creates a device with every setting and
  sensor. The broker connection can be changed at runtime.
- **Ethernet + PoE.** Fixed or DHCP address, `rumble-jungle.local` via mDNS.
- **OTA updates** from the web UI, with automatic rollback if the new firmware fails to start.

## One input or two

Both builds use the same firmware, the same perfboard and the same box size. The second input
is an add-on: you can build with one input today and solder in the second ADC later.

| | One input | Two inputs |
|---|---|---|
| For | A turntable (or any single source) | Two sources, e.g. turntable and cassette deck |
| PCM1808 ADC modules | 1 | 2 |
| RCA jacks | 2 | 4 |
| Perfboard drawing | [`docs/perfboard-single.svg`](docs/perfboard-single.svg) | [`docs/perfboard.svg`](docs/perfboard.svg) |
| Box to print | [`box-single.stl`](hardware/stl/box-single.stl) | [`box.stl`](hardware/stl/box.stl) |
| Setting *Second input* (Inputs page) | off, the default | switch it on |
| Stream, Sonos auto play, rumble filter, equalizer, Home Assistant, OTA | ✓ | ✓ |
| Source selection: Auto / A / B / Mix, priority input, cross-fade | – | ✓ |
| Level meter, name, trim and threshold | for the one input | per input |

With one input the web UI and Home Assistant show a single input and nothing about source
selection. Everything in this README that only applies to the second input is marked
**(two inputs)**.

A device that was set up with firmware 1.2 or older keeps two inputs after an update; switch
*Second input* off if it only has one ADC.

## Why Rumble Jungle

Getting vinyl onto network speakers usually means a Sonos Port or Five, or a Raspberry Pi
running Icecast and Darkice. Rumble Jungle is a small dedicated box instead:

- **Boots in seconds and has no SD card** to corrupt. Pull the plug whenever you like.
- **One cable.** Power and network both come over Ethernet (PoE); there is no Wi-Fi to drop out.
- **It knows when a record is playing** and switches your Sonos speakers on and off with the
  music.
- **Made for vinyl:** rumble filter, equalizer and limiter are built in.
- **Cheap, common parts**, a perfboard layout and a 3D printable case are included.

## Hardware

| Part | One input | Two inputs | Notes |
|---|---|---|---|
| Waveshare **ESP32-P4-ETH-M** | 1 | 1 | ESP32-P4-ETH with the PoE module. Powered over PoE or USB-C. |
| **PCM1808** ADC module | 1 | 2 | Common low-cost I2S breakout, 24 bit / 44.1 kHz. The perfboard layout is drawn for the purple **CJMCU-1808** (33.5 x 27 mm). **Two capacitors have to come off each module**, see [here](#before-you-solder-remove-two-capacitors-from-each-adc-module) |
| Panel RCA (cinch) jack | 2 | 4 | Left and right per input |
| Perfboard 7 x 9 cm | 1 | 1 | 24 x 31 holes |
| Female header 1 x 20, 8.5 mm high | 2 | 2 | The ESP32 board plugs into them |
| 10 µH inductor, 100 µF capacitor, 2 x 33 Ω | 1 set | 1 set | Supply filter and clock resistors, see [Perfboard and enclosure](#perfboard-and-enclosure) |
| Phono preamp | | | Only for a turntable without a built-in preamp (MM cartridge) |

The board has no Wi-Fi radio; the device connects over Ethernet only. The on-board ES8311 codec
is not used.

## Wiring

### Header pinout (Waveshare ESP32-P4-ETH)

The board has a 2 x 20 pin header (Raspberry Pi Pico layout). Pin 1 is next to the USB-C
connector. The marked pins are used by Rumble Jungle: the audio signals are on the left-hand
row, the supply is on the right-hand row. With one input there is only ADC A, and GPIO19 stays
free.

```
                                             USB-C
                                        ┌────────────┐
                              GPIO54  1 │ ●        ● │ 40 VBUS
DATA B <- OUT of ADC B   ▶    GPIO19  2 │ ●        ● │ 39 VSYS   ◀ 5 V for the ADCs
                                 GND  3 │ ●        ● │ 38 GND    ◀ ground for the ADCs
                              GPIO18  4 │ ●        ● │ 37 3V3_EN (leave open)
                              GPIO17  5 │ ●        ● │ 36 3V3    ◀ 3.3 V for the ADCs
                              GPIO16  6 │ ●        ● │ 35 GPIO20
                              GPIO15  7 │ ●        ● │ 34 GPIO21
                                 GND  8 │ ●        ● │ 33 GND
BCK    -> BCK of A and B ▶    GPIO14  9 │ ●        ● │ 32 GPIO22
                               GPIO6 10 │ ●        ● │ 31 GPIO23
DATA A <- OUT of ADC A   ▶     GPIO5 11 │ ●        ● │ 30 RUN (reset)
LRCK   -> LRC of A and B ▶     GPIO4 12 │ ●        ● │ 29 GPIO26
                                 GND 13 │ ●        ● │ 28 GND
MCLK   -> SCK of A and B ▶     GPIO3 14 │ ●        ● │ 27 GPIO27
                               GPIO2 15 │ ●        ● │ 26 GPIO32
                           GPIO8 SCL 16 │ ●        ● │ 25 GPIO33
                           GPIO7 SDA 17 │ ●        ● │ 24 GPIO46
                                 GND 18 │ ●        ● │ 23 GND
                              GPIO24 19 │ ●        ● │ 22 GPIO47
                              GPIO25 20 │ ●        ● │ 21 GPIO48
                                        └────────────┘
                                           RJ45 / PoE
```

Pinout taken from the silkscreen in the
[Waveshare ESP32-P4-ETH datasheet](https://files.waveshare.com/wiki/ESP32-P4-ETH/ESP32-P4-ETH-datasheet.pdf).
Check the labels on your board before wiring; all GPIOs can be changed in `main/config.h`.

### Connections

The ESP32 drives the three clock lines and the ADC runs as a slave of that clock. A second ADC
shares the same three clock lines and both supplies, so the inputs stay sample-synchronous; it
only needs one pin of its own for its data. **With one input, wire the column of ADC A and
ignore the last column.**

| Signal | ESP32-P4 pin (header) | PCM1808 **A** | PCM1808 **B** (two inputs) |
|---|---|---|---|
| Master clock 11.29 MHz | GPIO3 (14) | SCK | SCK |
| Bit clock 2.82 MHz | GPIO14 (9) | BCK | BCK |
| Word clock 44.1 kHz | GPIO4 (12) | LRC | LRC |
| Audio data A | GPIO5 (11) | OUT | – |
| Audio data B | GPIO19 (2) | – | OUT |
| 5 V analog supply | VSYS (39) | 5V | 5V |
| 3.3 V digital supply | 3V3 (36) | 3.3V | 3.3V |
| Ground | GND (38) | GND | GND |
| Format / mode | – | FMT, MD0, MD1 -> GND | FMT, MD0, MD1 -> GND |
| Audio in | – | LIN, RIN, AGND <- source A | LIN, RIN, AGND <- source B |

```mermaid
flowchart LR
    subgraph ESP["ESP32-P4-ETH-M"]
        MCLK["GPIO3 MCLK"]
        BCK["GPIO14 BCK"]
        WS["GPIO4 LRCK"]
        DA["GPIO5 DATA A"]
        DB["GPIO19 DATA B"]
        P5["VSYS 5 V"]
        P3["3V3"]
        G["GND"]
    end
    subgraph A["PCM1808 A (Aux 1)"]
        A_SCK[SCK]; A_BCK[BCK]; A_LRC[LRC]; A_OUT[OUT]; A_5[5V]; A_3[3.3V]; A_G["GND, FMT, MD0, MD1"]
    end
    subgraph B["PCM1808 B (Aux 2), two inputs only"]
        B_SCK[SCK]; B_BCK[BCK]; B_LRC[LRC]; B_OUT[OUT]; B_5[5V]; B_3[3.3V]; B_G["GND, FMT, MD0, MD1"]
    end
    MCLK --> A_SCK & B_SCK
    BCK --> A_BCK & B_BCK
    WS --> A_LRC & B_LRC
    A_OUT --> DA
    B_OUT --> DB
    P5 --- A_5 & B_5
    P3 --- A_3 & B_3
    G --- A_G & B_G
```

**Mode pins:** FMT = low selects the I2S format, MD0 = MD1 = low selects slave mode (the
ADC takes its clocks from the ESP32). Many modules already pull these pins low; then leave them
unconnected. Some modules label the 3.3 V pin *VDD* and the 5 V pin *VCC*; the CJMCU-1808
prints FMT as *FMY*.

**Wiring tips**

- Keep the clock wires short (under 10 cm). A 33 Ω series resistor at the ESP32 end of MCLK
  and BCK reduces ringing. **(Two inputs)** Run each clock from the ESP32 pin to one ADC and
  continue to the second ADC (daisy chain), or split it right at the header.
- Use a solid common ground. Twist each clock wire with a ground wire if the runs are longer.
- **Noise:** the PoE converter is a switching regulator. Feed the 5 V analog supply of the ADCs
  through a small LC filter (e.g. 10 µH + 100 µF) or a separate 5 V LDO.
- With a turntable, connect its ground wire to the phono preamp, not to the ESP32.
- **(Two inputs)** If input B stays silent while input A works, see
  [Troubleshooting](#troubleshooting).

## Perfboard and enclosure

Everything fits on a common 7 x 9 cm paper perfboard (24 x 31 holes): the ESP32 board plugs
into two female headers, and the ADC module is soldered on with its pin headers. All
connections are wires on the solder side; the drawings show both sides.

### Before you solder: remove two capacitors from each ADC module

> [!IMPORTANT]
> **As delivered, the CJMCU-1808 sounds dull: it cuts everything above about 190 Hz.**
> Unsolder two small capacitors on every module before you build it in. It takes a minute per
> module, and without it the stream has almost no treble.

<p align="center"><img src="docs/cjmcu-1808-capacitors.jpg" alt="CJMCU-1808 PCM1808 ADC module with the two input capacitors that have to be removed circled in red, next to the resistors marked 103" width="100%"></p>

- **Which parts:** between the two input electrolytics (next to LIN / RIN) and the chip, each
  channel has a resistor marked `103` (10 kΩ) and right beside it a small beige, unmarked
  capacitor. The two capacitors circled in red have to go.
- **How:** put the tip of the iron with a little solder across the capacitor, wait a moment
  and push it off. Leave the two pads open. **Do not bridge them:** the capacitor goes from
  the signal to ground, so a bridge would short the input.
- **What stays:** the `103` resistors and the three beige capacitors on the other side of the
  chip (they belong to the supply).

The resistor and the capacitor form a low-pass filter in front of the ADC. From the measured
190 Hz the capacitor must be about 100 nF; a filter meant to keep out frequencies above the
audio band would need about 1 nF here, so this looks like a wrong value on the module. The
PCM1808 does not need the capacitor: its datasheet only asks for the coupling capacitor.

Measured on a finished device with test tones on the input, relative to 1 kHz:

| Frequency | As delivered | Capacitors removed |
|---|---|---|
| 100 Hz | +13.6 dB | 0.0 dB |
| 4 kHz | −12.0 dB | −0.1 dB |
| 8 kHz | −18.4 dB | −0.1 dB |
| 16 kHz | −26.5 dB | −0.1 dB |

### Board with one input

<p align="center"><img src="docs/perfboard-single.svg" alt="Perfboard layout for the ESP32-P4-ETH and one PCM1808 ADC module: component side, solder side, wire colours and parts list" width="100%"></p>

Eleven wires, and none crosses another. The ADC sits right above the ESP32, with its
signal header lined up with the ESP32 pins, so the clock wires are about 5 mm long. The two
supply wires start at the ESP32's other pin row, leave between the two rows on the left and
run up the left edge.

### Board with two inputs

<p align="center"><img src="docs/perfboard.svg" alt="Perfboard layout for the ESP32-P4-ETH and two PCM1808 ADC modules: component side, solder side, wire colours and parts list" width="100%"></p>

The same board with **ADC B** added above ADC A, shifted to the right, so its signal header sits right
next to A's second header: 3.3 V and ground only take a short hop. Nothing of the one-input board moves, which means you can add the second
ADC and its seven wires later.

### Notes for both boards

- **Board orientation:** silkscreen numbers 1 to 7 down the right edge, letters A to E along
  the bottom edge. The ESP32 uses the last eight rows, with its RJ45 jack hanging over the
  left edge and its pins 1 to 20 towards the ADCs.
- The firmware's I2S pins are chosen for this layout (GPIO3, 4, 5, 14 and 19).
- **MD0, MD1 and FMY** are bridged to GND on each module (slave mode, I2S format).
- **Two capacitors are removed from each module** before it goes on the board, see
  [above](#before-you-solder-remove-two-capacitors-from-each-adc-module).
- The 5 V supply of the ADCs runs through **L1 + C1**, which lie flat under the ESP32. L1
  lies across the 3.3 V wire, which runs on the other side of the board.
  **R1/R2** (33 Ω, 1206 SMD) lie on the solder side in the one free row between ADC A and the
  ESP32, in the MCLK and BCK lines; a plain wire bridge works too.
- **The female headers are required.** They lift the ESP32 11 mm above the perfboard, which
  makes room for L1, C1 and the parts on its underside, and the case openings are placed for
  this height.
- The audio inputs are soldered straight to the modules' RIN / – / LIN pins with shielded
  cable and go to the RCA jacks in the back wall.
- The drawings are generated by [`hardware/perfboard.py`](hardware/perfboard.py) from the
  measured CJMCU-1808 (33.5 x 27 mm, headers 25.4 mm apart). The script refuses to draw a
  layout with crossing wires, shorted nets or parts hanging over the edge. The board itself
  is described in [`hardware/layout.py`](hardware/layout.py).

### 3D printed box

<p align="center"><img src="docs/enclosure.png" alt="3D printed enclosure for the ESP32-P4 audio streamer with the Rumble Jungle logo on the lid" width="70%"></p>

Print the lid [`lid.stl`](hardware/stl/lid.stl) and one of two boxes:
[`box-single.stl`](hardware/stl/box-single.stl) for one input or
[`box.stl`](hardware/stl/box.stl) for two. They only differ in the RCA holes; the picture shows
the side they have in common. The box (outside 90 x 99 x 44 mm) has:

- an opening for the RJ45 jack (LAN / PoE) and one for USB-C;
- RCA holes in the back wall: two labelled AUX, L / R (one input), or four labelled AUX 1 /
  AUX 2, L / R (two inputs);
- four standoffs for the perfboard (M3 x 6 self-tapping screws). They match the board's
  mounting holes, 58.4 x 83.1 mm apart. **Measure yours before printing**; if they differ,
  change `HOLE_DY`, `GRID_X0` and `GRID_Y0` in [`hardware/layout.py`](hardware/layout.py);
- a lid with the Rumble Jungle logo, held by four M3 x 10 self-tapping screws.

Print box and lid in PLA or PETG with 0.2 mm layers and no supports: the box opening up, the lid
logo up. Swap the filament at 2.4 mm for a two-colour logo.

Assembly: solder everything except the ESP32. With the RCA holes at the back, the Ethernet
opening is on the left, as in the drawings. Lower the perfboard into the box about 1 cm to the
left of its place, slide it right under the two lid screw bosses and screw it down. Plug in the ESP32 last (its edge covers the two front screws), then fit the RCA jacks.

How the heights add up, measured from the outside bottom of the box:

| Level | Height |
|---|---|
| Floor | 2.0 mm |
| Standoffs, perfboard underside | 7.0 mm |
| Perfboard top | 8.6 mm |
| ESP32 underside (8.5 mm female header + 2.5 mm pin header plastic) | 19.6 mm |
| RJ45 jack and its opening | 21 to 35 mm |
| Top of the walls | 41.0 mm |

The box is parametric. Change the values at the top of
[`hardware/enclosure.py`](hardware/enclosure.py) (for example `RCA_HOLE_D` for the thread of
your RCA jacks, default 8 mm, or `IN_Z` for the inner height) and regenerate. If your
headers are lower or higher, set `ESP_STACK` in `layout.py` and the openings follow:

```sh
python3 -m venv .venv && .venv/bin/pip install -r hardware/requirements.txt
.venv/bin/python hardware/enclosure.py    # writes hardware/stl/*.stl
python3 hardware/perfboard.py             # writes docs/perfboard.svg and perfboard-single.svg
```

## Build and flash

Requires **ESP-IDF 5.5.2 or newer** (5.5.0 and 5.5.1 do not support ESP32-P4 chip revision 3).

```sh
idf.py set-target esp32p4
idf.py build flash monitor
```

The `esp_audio_codec` and `mdns` components are downloaded automatically on the first build.
There is nothing to configure before building: all user settings live in flash and are edited
in the web UI. Pins and structural constants (number of EQ bands, sample rate) are in
`main/config.h`.

The firmware targets ESP32-P4 chip revision 3.0 or newer (current Waveshare boards ship with
v3.x; the revision is shown in the boot log and by `esptool.py chip_id`). Early boards with
revision < 3 need `esp_audio_codec` < 2.6 in `main/idf_component.yml` and the option
`ESP32P4_SELECTS_REV_LESS_V3` in `sdkconfig.defaults`.

## First start

1. Connect Ethernet (PoE or USB-C power). The device gets an address via DHCP.
2. Open **http://rumble-jungle.local/**. Or look up the IP in your router or in the serial
   log, which prints the web UI and stream URLs.
3. **(Two inputs)** Switch on **Second input** on the **Inputs** page. A new device starts
   with one input.
4. On the **Inputs** page, name the input and set its signal threshold: play something and
   watch the meter, then set the yellow mark between the noise floor and the music level.
5. Play **http://&lt;ip&gt;:8000/stream.aac** in VLC to check the stream.
6. Sonos: pick your speaker on the **Connect** page, see [For Sonos users](#for-sonos-users).
7. Optional: enable MQTT on the **Connect** page. Home Assistant picks the device up
   automatically.

Give the board a fixed address (DHCP reservation or a static IP on the Connect page), so the
stream URL never changes.

## Web UI

<p align="center"><img src="docs/screenshot-desktop.png" alt="Rumble Jungle web UI on a desktop, built with two inputs: active source, source selection, two level meters, stream URL and the button that stops the Sonos speaker" width="100%"></p>
<p align="center"><em>The Live page of a device with two inputs. With one input there is one
level meter and no source selection, as in the picture at the top.</em></p>

| Page | What you can do |
|---|---|
| **Live** | See what is on air, live level meter, stream URL with copy button, listener count, play or stop the Sonos speaker; title, artist and cover of the song if song recognition is on. **(Two inputs)** Switch the source (Auto / A / B / Mix) |
| **Sound** | Equalizer with response curve (tap a band to tune frequency and Q), rumble filter, output gain, auto headroom, clipping indicator |
| **Inputs** | Input name, trim, signal threshold drawn over the live meter, signal on/off delays, second input on or off. **(Two inputs)** Priority input and crossfade |
| **Connect** | Sonos speaker, auto play and auto stop; MQTT broker, credentials, topics, device name; hostname, DHCP or static IP; song recognition and its API key |
| **System** | Stream bitrate and station name, device info, firmware update, restart, factory reset |

Changes save immediately. Changes made via MQTT or Home Assistant show up in an open browser
within a second. Network changes take effect after a restart; the UI offers one.

## Signal detection

The input counts as **playing** when its level stays above its threshold for the *signal on*
delay (default 1.5 s). It counts as **silent** after the *signal off* delay (default 20 s,
which bridges the gaps between tracks). The level is measured after the input trim. This is
what starts and stops your Sonos speaker and what Home Assistant sees as *Signal*.

## Source selection (two inputs)

With one input there is nothing to select: it is always on air. With *Second input* switched
on, the Live page offers four modes:

| Mode | Behaviour |
|---|---|
| **Auto** (default) | The input that is playing stays on air until it goes silent; there are no interruptions. When it stops and the other input plays, the mixer switches over. If both start together, the priority input wins. |
| **Input A / B** | Always this input. |
| **Mix** | Both inputs summed (each with its trim); the soft limiter catches overloads. |

## For Sonos users

Open the **Connect** page. The device searches the network for Sonos speakers; pick one from
the list. That is all:

| Situation | What happens |
|---|---|
| A record starts | The speaker starts playing the stream. If it does not answer, the device tries again twice, 5 s apart. |
| The record ends | The speaker stops after the *signal off* delay, but only if it is still playing the Rumble Jungle stream. TV sound or other music is never stopped. |
| You stop the speaker or play something else during a record | That is respected. The speaker starts again with the next record (or the next side). |
| The speaker is in a group or a stereo pair | The whole group plays. |
| The speaker gets a new IP address | It is found again by its ID. |

- **Auto play takes over the speaker**, even if it is playing something else: needle down,
  music on. Switch off *Start when a record plays* if you prefer to start it yourself.
- *Play now* and *Stop* on the Connect page and the button on the Live page control the speaker
  by hand. The station name from the **System** page is what the Sonos app shows.
- **(Two inputs)** "A record plays" means signal on the input that is on air. With the source
  fixed to input A, music on input B does not start the speaker.
- **Speakers in another network (VLAN)** are not found by the search. Open *Enter IP address
  manually* and type the address of the speaker; this works if your router lets the device
  reach the speaker on port 1400 and the speaker reach the device on port 8000.
- Sonos Ace headphones cannot be selected; they are not part of the Sonos network.
- Without a selected speaker the feature is off and the device sends nothing to your speakers.

The device talks to the speakers directly over the local UPnP interface (port 1400), the same
one the Sonos app uses. No account and no cloud are involved.

## Song recognition

Rumble Jungle can find out which song is playing, the way Shazam does, and show title, artist,
album and cover:

| Where | What |
|---|---|
| Web UI | Title, artist, album, year and cover on the Live page |
| Home Assistant, MQTT | Sensors for title, artist and album, and the cover as an image |
| Stream | "Artist - Title" for players that show the title of a radio stream |

> **New.** Tested on one device with a real AudioTag key: recognition, cover and the title in
> the stream work. Not checked yet: how well the gaps between tracks are found over whole
> records, the entities in Home Assistant and what the Sonos app shows. Please report what
> you see.

**It is off by default, because it sends audio to the internet.** While it is on:

- 12 seconds of every track go to [AudioTag](https://audiotag.info), the recognition service.
- Artist and album go to [MusicBrainz](https://musicbrainz.org), which knows the cover. The
  picture itself is loaded from the Cover Art Archive by your browser or Home Assistant.

While it is off, the device makes none of these requests and the stream is exactly what it
was before.

### Setting it up

1. Create a free account at [user.audiotag.info](https://user.audiotag.info) and copy your
   API key.
2. Open the **Connect** page, paste the key into *AudioTag API key* and switch *Song
   recognition* on.
3. Play a record. Expect the name some 20 to 30 seconds into the song.

AudioTag counts the seconds of audio you send. 3 hours per month are free, which is about
900 songs at 12 seconds each, or roughly 75 LPs. 12 seconds is the least AudioTag accepts; a
shorter clip is rejected and still counted. Beyond that AudioTag only charges if you
have bought credit.

### How it works

- **A new track** is music that comes back after at least a second of quiet: the gap between two
  songs, or the needle dropping. Quiet means 25 dB below the music that was playing, because
  the groove between two songs crackles louder than the signal threshold. The device waits 3 seconds,
  records 12 seconds and sends them off.
- **Not found?** It tries twice more, 20 seconds apart, with another part of the song.
- **AudioTag refuses** (wrong key, allowance used up)? The device stops asking for an hour,
  because a refused clip is counted against the allowance as well. A new key, switching song
  recognition off and on, or the round arrow on the Live page ends the pause.
- **Several albums?** AudioTag lists every album a song appears on. The oldest one wins, which
  is usually the original album and not a compilation.
- **Cover.** MusicBrainz is searched for artist and album. If nothing fits, the song is shown
  without a cover.
- **The record ends:** the song is cleared, together with the signal.
- **(Two inputs)** Putting another input on air counts as a new track.
- The round arrow next to the song on the Live page recognises the current song again.

### Limits

- Records without gaps (live albums, DJ mixes) are recognised once per side. Use the round
  arrow for the songs in between.
- A very quiet passage can look like a gap. Then the song is recognised a second time, which
  costs another 12 seconds of the allowance.
- Rare pressings, live recordings and classical music are often not found.
- The cover is looked up by name, so it can be missing or show another edition.
- Players decide what they do with the stream title. Whether the Sonos app shows it has not
  been tested yet; the cover does not reach the Sonos app in any case.
- The timing (12 s clip, 3 attempts and so on) is set in `main/config.h`.

## Home Assistant

Enable MQTT in the web UI and enter your broker (e.g. `mqtt://homeassistant.local:1883` with the
user of the Mosquitto add-on). A device **Rumble Jungle** appears automatically (Home Assistant
2025.10 or newer):

| Entity | Type | Purpose |
|---|---|---|
| Signal | binary sensor | On while music is playing |
| Active Source | sensor | Name of the input on air or `None`; with two inputs also `Mix` |
| *Aux 1* Level | sensor | Input level in dBFS |
| *Aux 1* Signal | binary sensor | The input is playing |
| *Aux 1* Trim, *Aux 1* Threshold | number | Input gain and detection threshold |
| Input A Name | text | Rename the input |
| Signal On Delay, Signal Off Delay | number | Signal detection timing |
| Equalizer, EQ 1…5 Gain / Frequency / Q | switch, number | Equalizer |
| Reset Equalizer | button | All bands flat, default frequencies |
| Rumble Filter, Rumble Filter Frequency | switch, number | Subsonic filter |
| Output Gain, Auto Headroom | number, switch | Output level |
| Stream Bitrate, Stream Name | select, text | Stream settings |
| Sonos Auto Play, Sonos Auto Stop | switch | Start and stop the selected Sonos speaker with the music |
| Song Recognition | switch | Song recognition on or off (the API key is entered in the web UI) |
| Clipping | binary sensor | The limiter is active (lower the gain) |
| Listeners | sensor | Connected players |
| Active Input | sensor (enum) | `a` or `none` (with two inputs also `b`, `mix`), handy for automations |
| Stream URL, IP Address, Uptime | sensor | Diagnostics |
| Restart | button | Restart the device |

**(Two inputs)** These entities are added when *Second input* is switched on, and removed again
when it is switched off:

| Entity | Type | Purpose |
|---|---|---|
| *Aux 2* Level, *Aux 2* Signal | sensor, binary sensor | Level and playing state of input B |
| *Aux 2* Trim, *Aux 2* Threshold, Input B Name | number, text | Settings of input B |
| Source Mode | select | Auto / Input A / Input B / Mix |
| Priority Input | select | Input that wins in auto mode |
| Crossfade Time | number | How long switching between the inputs takes |

These entities are added when *Song recognition* is switched on, and removed again when it is
switched off:

| Entity | Type | Purpose |
|---|---|---|
| Song Title, Song Artist, Song Album | sensor | The song that is playing, `unknown` if there is none. Song Title carries year, cover URL and state as attributes |
| Song Cover | image | The cover of the album, or a picture of a record if there is none |

The device page links to the web UI. Entity names follow the input names you set (`Aux 1` and
`Aux 2` are the defaults).

### Example automations

Sonos speakers do not need an automation, see [For Sonos users](#for-sonos-users). For other
players: start the living room speakers when a record plays, stop them when it ends:

```yaml
alias: Rumble Jungle starts living room
triggers:
  - trigger: state
    entity_id: binary_sensor.rumble_jungle_signal
    to: "on"
actions:
  - action: media_player.play_media
    target:
      entity_id: media_player.living_room
    data:
      media_content_id: "http://192.168.1.50:8000/stream.aac"
      media_content_type: music
```

```yaml
alias: Rumble Jungle stops living room
triggers:
  - trigger: state
    entity_id: binary_sensor.rumble_jungle_signal
    to: "off"
actions:
  - action: media_player.media_stop
    target:
      entity_id: media_player.living_room
```

**(Two inputs)** Only follow input A: use `sensor.rumble_jungle_active_input` with `to: "a"`.

If Sonos treats the stream like a file and stops, pass it as a radio stream instead:
`x-rincon-mp3radio://192.168.1.50:8000/stream.aac`. Expect a few seconds of latency on Sonos;
this comes from its internal buffering.

## MQTT topics

Any MQTT client can use the same topics. Below the base topic (default `rumble_jungle`):

| Topic | Direction | Payload |
|---|---|---|
| `status` | device -> | `online` / `offline` (retained, last will) |
| `signal` | device -> | `ON` / `OFF`: music is playing |
| `active_source` | device -> | Input name or `None`; with two inputs also `Mix` |
| `active_input` | device -> | `a`, `none`; with two inputs also `b`, `mix` |
| `in_a_signal`, `in_b_signal` | device -> | `ON` / `OFF` per input |
| `in_a_level`, `in_b_level` | device -> | dBFS, every 5 s when changed |
| `clipping` | device -> | `ON` / `OFF` |
| `listeners`, `stream_url`, `ip`, `uptime` | device -> | |
| `song` | device -> | The song as JSON: `{"state", "title", "artist", "album", "year", "cover"}`. `state` is `off`, `idle`, `listening`, `identifying`, `found`, `not_found` or `error` |
| `song_cover` | device -> | URL of the cover, or of a picture of a record if there is none |
| `<setting>` | device -> | Current value (retained) |
| `<setting>/set` | -> device | New value |
| `eq_reset/set`, `restart/set` | -> device | `PRESS` |

Settings: `in_a_name`, `in_a_trim`, `in_a_threshold`, `signal_on_ms`, `signal_off_ms`,
`rumble`, `rumble_freq`, `eq`, `eq<N>_gain`, `eq<N>_freq`, `eq<N>_q`, `output_gain`,
`auto_headroom`, `bitrate`, `stream_name`, `sonos_autoplay`, `sonos_autostop`, `song_enabled`.

**(Two inputs)** `source_mode` (`Auto`, `Input A`, `Input B`, `Mix`; or `auto`, `a`, `b`,
`mix`), `priority`, `xfade_ms`, `in_b_name`, `in_b_trim`, `in_b_threshold`. With one input
these topics exist but have no effect, and `in_b_signal` stays `OFF`.

The Sonos speaker, the second input (`two_inputs`) and the AudioTag API key are set in the
web UI.

```
rumble_jungle/source_mode/set   -> Mix        (two inputs)
rumble_jungle/eq2_gain/set      -> 3.5
rumble_jungle/rumble/set        -> ON
```

Values outside the allowed range are clamped. The state topic always reports the value actually
in use.

## HTTP API

The web UI uses a small JSON API, which you can also use from scripts:

| Request | Purpose |
|---|---|
| `GET /api/status` | Live status: active source, levels of the one or two inputs, listeners, network, MQTT and Sonos state, the song |
| `GET /api/settings` | All settings plus metadata (ranges, options) |
| `PATCH /api/settings` | Change settings: `{"rumble": true, "eq2_gain": 3.5}`. `{"two_inputs": true}` switches the second input on |
| `POST /api/eq/reset` | Flat equalizer |
| `GET /api/sonos` | Result of the last speaker search: `{"scanning", "scanned", "speakers": [{"name", "ip", "uuid"}]}` |
| `POST /api/sonos/scan` | Search for Sonos speakers (takes about 3 s, poll `GET /api/sonos`) |
| `POST /api/sonos/play`, `POST /api/sonos/stop` | Start or stop the stream on the selected speaker; `409` if none is selected |
| `POST /api/song/identify` | Recognise the song that is playing again, now; `409` if song recognition is off or nothing is playing. An optional body `{"seconds": 20}` sends a longer clip (12 to 30 s), which can help with a song that is not found |
| `POST /api/restart` | Restart |
| `POST /api/factory_reset` | Erase all settings, body `{"confirm": "RESET"}` |
| `POST /api/ota` | Firmware image as the raw request body |

```sh
curl -X PATCH http://rumble-jungle.local/api/settings -d '{"eq2_gain":3.5}'
curl -X POST http://rumble-jungle.local/api/sonos/play
curl --data-binary @build/rumble_jungle.bin http://rumble-jungle.local/api/ota
```

The Sonos speaker is a setting like any other: `sonos_ip`, `sonos_name` and `sonos_uuid` (set
all three from an entry of `GET /api/sonos`, or only `sonos_ip` and clear the other two).
`/api/status` reports `"sonos": {"state", "error"}` with the states `idle`, `starting`,
`playing`, `stopping` and `error`.

Song recognition is switched on with `song_enabled` and `song_api_key`; the key is never sent
back, `song_api_key_set` says whether there is one. `/api/status` reports
`"song": {"enabled", "state", "title", "artist", "album", "year", "cover", "error"}`.

The stream itself is served on port 8000: `http://<ip>:8000/stream.aac` (ADTS AAC-LC, stereo).
Up to 4 players can listen at the same time.

## Audio processing

```
One input:    ADC A -> trim -> rumble filter -> equalizer -> output gain -> soft limiter -> AAC

Two inputs:   ADC A -> trim -+
                             +-> source select / cross-fade -> rumble filter -> ... -> AAC
              ADC B -> trim -+
```

- **Rumble filter:** 4th-order Butterworth high-pass (24 dB/octave), default 20 Hz. Removes
  subsonic noise from warped records and tonearm movement.
- **Equalizer:** 5 bands. The first band is a low shelf, the last a high shelf, the others are
  peaking filters. Default frequencies: 60, 250, 1000, 4000, 12000 Hz.
- **Auto headroom:** lowers the output gain by the largest EQ boost, so boosting the bass does
  not overload the signal.
- **Soft limiter:** above −1 dBFS the signal is compressed smoothly instead of clipping hard.
- Setting changes are cross-faded over one audio block (~23 ms), so moving a slider does not
  click. Processing runs in 32-bit float on the full 24-bit input.
- **Bitrate:** 128 to 320 kbit/s (default 192). Changes apply live; players keep playing.

Band count, default frequencies and Q values, and all allowed ranges are set in `main/config.h`.
When you change `EQ_BANDS`, the stored audio settings are reset to the defaults.

## Firmware update

Open **System -> Firmware update** in the web UI and upload `build/rumble_jungle.bin`. The device
restarts into the new firmware. It is marked as good once audio runs and the network is up.
If it crashes or does not get there within 60 s, the bootloader returns to the previous
version.

## Changing the web UI

The UI sources are in `web/` (`index.html`, `app.js`, `app.css` with Tailwind CSS v4). The
firmware embeds the gzipped build output from `main/www/`, which is committed, so a normal
firmware build needs neither Node.js nor internet. After editing `web/`, run:

```sh
./tools/build_web.sh
```

The script downloads the Tailwind standalone CLI on first use (no Node.js required) and writes
`main/www/*.gz`. CI fails if the committed assets do not match the sources.

To work on the UI without hardware, `python3 tools/mock_ui.py` serves `web/` with a simulated
device at http://localhost:8080/. The screenshots in `docs/` are taken from it.

## Tests

```sh
./test/run.sh                 # host tests (plain C, no ESP-IDF needed), also run by CI
python3 tools/mock_sonos.py   # a Sonos household for trying the Sonos feature without speakers
python3 tools/audiotag_try.py clip.aac   # what does AudioTag say to this file? (needs your key)
```

The mock household answers the speaker search and the UPnP calls, and opens the stream like a
speaker would. Run it on a computer in the same network as the device.

## FAQ

**Can I play vinyl on Sonos without a Sonos Port, Amp or Five?**
That is what this project is for. Sonos plays the stream like an internet radio station. Pick
your speaker in the web UI and it starts whenever a record plays, see
[For Sonos users](#for-sonos-users). There is nothing to set up in the Sonos app.

**Which players work?**
Anything that plays an AAC (ADTS) radio stream over HTTP should work: Sonos, VLC, Home
Assistant media players, most internet radios. Up to 4 players can listen at once.

**How much delay is there?**
Most of it comes from the player: players buffer radio streams, so expect a few seconds on
Sonos. That is fine for listening to records, but not for TV sound.

**Do I need a phono preamp?**
Yes, unless your turntable has one built in. The PCM1808 inputs are line level.

**Does it work over Wi-Fi?**
No. The ESP32-P4 has no radio, and wired Ethernet is what keeps the stream free of dropouts.
The players can of course be on Wi-Fi.

**Do I need two ADC modules?**
No. One is enough for a turntable, and that is what a new device is set up for. The second
ADC is for a second source. See [One input or two](#one-input-or-two).

**Can I add the second input later?**
Yes. Solder ADC B and its wires onto the same perfboard, switch on *Second input* on the
Inputs page, and print the box with four RCA holes (or drill two more).

**What is the second input good for?**
A second source on the same stream, for example a cassette deck or a CD player next to the
turntable. Whichever is playing goes on air, so your speakers always play one station.

**Is the audio compressed?**
Yes, AAC-LC at 128 to 320 kbit/s (192 by default), encoded from the 24-bit ADC signal.

**Does the device send anything to the internet?**
Not unless you switch on [song recognition](#song-recognition). That sends 12 seconds of every
track to AudioTag and the names of artist and album to MusicBrainz. Everything else stays in
your network.

## Troubleshooting

| Problem | Fix |
|---|---|
| No web UI, no IP in the log | Check the Ethernet cable / PoE switch. The log shows `Link up` when the PHY is connected. |
| Sound is dull, hardly any treble | The CJMCU-1808 has a low-pass at its inputs: [unsolder two capacitors on each module](#before-you-solder-remove-two-capacitors-from-each-adc-module). |
| Input silent (level −120 dB) | Check MCLK/BCK/LRC wiring and that FMT/MD0/MD1 are low. Measure ~11.3 MHz on GPIO3. |
| The second input does not show up | Switch on *Second input* on the Inputs page. A new device starts with one input. |
| (Two inputs) Input A works, input B is silent | The second I2S controller reads its clocks from the same pins. On some boards this internal loopback may not work: set `PIN_I2S_B_BCLK` / `PIN_I2S_B_WS` in `main/config.h` to two free GPIOs (e.g. 15 and 16) and bridge them to GPIO14 / GPIO4 with jumper wires. |
| Hum or hiss | Filter the 5 V supply of the ADCs (see Wiring), keep a turntable's ground at the preamp, use shielded cables. |
| Clipping lights up | Lower the input trim or the output gain, or enable auto headroom. |
| Music is not detected, or the speaker stops between tracks | Lower the signal threshold on the Inputs page, or increase the signal off delay. |
| (Two inputs) Source keeps switching | Raise the threshold of the noisy input, or increase the signal off delay. |
| Song recognition: "API key missing" | Paste your AudioTag key on the Connect page. |
| Song recognition: "AudioTag is not reachable" | The device needs internet access and a DNS server. With a static IP, check gateway and DNS on the Connect page. |
| Song recognition: an error that starts with "AudioTag:" | That is the answer of AudioTag, for example a wrong key or a used-up allowance. Check your account at user.audiotag.info. The device then waits an hour before it asks again; a new key or the round arrow on the Live page ends the wait. |
| Songs are recognised twice, or the wrong moment counts as a new track | The gap between tracks is a drop of 25 dB below the music for a second. A very quiet passage looks the same; so does a record whose gaps crackle loudly, which then counts as one track. `SONG_GAP_DROP_DB` in `main/config.h` sets the drop. |
| The Sonos search finds nothing | The speakers must be in the same network as the device. Across VLANs, enter the IP address of the speaker by hand (Connect page). |
| Sonos: "Speaker not reachable" | The speaker is off or has a new address and does not answer the search. Press *Search* and pick it again. |
| Sonos: "Speaker cannot open the stream" | The speaker cannot reach the device on port 8000 (firewall, VLAN), or 4 players are already listening. |
| Home Assistant shows no device | Check the MQTT state on the Connect page. Discovery prefix must match HA (default `homeassistant`). |
| Can't reach the UI after a network change | Use the new static IP. If it is unknown or wrong, erase the settings with `idf.py erase-flash` and flash again; the device starts with DHCP. |

## Project layout

```
main/
  config.h          pins, EQ structure, defaults, ports (build time)
  app_config.h      validates config.h, derived constants
  main.c            startup sequence, OTA rollback check
  settings.c        runtime settings: field table, NVS storage, change listeners
  audio.c           dual I2S capture, processing chain, AAC encoding
  mixer.c           trim, metering, signal detection, source selection, cross-fade
  dsp.c             rumble filter, equalizer, gain
  dsp_filters.h     biquad filter design (RBJ Audio EQ Cookbook)
  stream_server.c   HTTP audio stream, one sender task per listener
  web_server.c      web UI, JSON API, OTA
  mqtt_ha.c         MQTT and Home Assistant discovery
  sonos.c           Sonos: speaker search, auto play and auto stop (UPnP)
  sonos_xml.c       the little XML that takes, without ESP-IDF dependencies
  songrec.c         song recognition: clip, AudioTag, cover lookup
  song_parse.c      reading the answers and the stream title, without ESP-IDF dependencies
  network.c         Ethernet, static IP, mDNS
  www/              built web UI (generated by tools/build_web.sh)
web/                web UI sources (HTML, JS, Tailwind CSS)
tools/
  build_web.sh      builds web/ into main/www/
  mock_ui.py        web UI with a simulated device
  mock_sonos.py     simulated Sonos household
test/               host tests (test/run.sh)
hardware/
  perfboard.py      perfboard drawing (docs/perfboard.svg)
  enclosure.py      3D printed box (hardware/stl/*.stl)
  layout.py         board geometry shared by both
partitions.csv      two 4 MB OTA app slots
.github/workflows/  CI: firmware build, host tests and web asset check
```

## License

This project is licensed under the [MIT License](LICENSE). It is completely free to use,
modify, adapt and share, for private and commercial purposes alike. The only condition is that
the license notice stays included.

## Contributing

Contributions, forks and improvements are very welcome: open an issue or a pull request.
Build reports are especially useful (which PCM1808 module, which perfboard, which players).
If Rumble Jungle is useful to you, a ⭐ on GitHub helps other people find it.
