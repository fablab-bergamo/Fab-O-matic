# Hardware revision 2.0 — design specification

Status: **specification only**. No schematic, layout or Gerber files exist for this revision yet.
This document lists what must change from rev 1.3 and why. Rev 1.3 has been converted to KiCad as
the starting point (see [KiCad migration](#kicad-migration)); the changes below are still to be drawn.

It comes from a review of rev 1.3 (August 2024 design files) against the component datasheets
and against the copper measured from the Gerbers. The problems found in rev 1.3 are listed as
errata in [`../README.md`](../README.md).

## Decisions taken

| Subject | Decision |
|---|---|
| Module | ESP32-S3-WROOM-1-**N4** (no PSRAM) instead of N4R8. Same footprint. It frees GPIO35/36/37, which the N4R8 wires to its octal PSRAM and which the board uses for the RFID reader. |
| Copper | **2 oz** outer copper, to be ordered explicitly (JLCPCB default is 1 oz, and the rev 1.3 design rules were the 1 oz set). |
| LCD | The LCD module sits about 15 mm above the bottom side on its pin headers. That gap is the clearance between the module and the solder joints under it. |
| Buzzer | Common low-cost 12 mm **active** buzzer (built-in oscillator), not the passive piezo of the rev 1.3 BOM. |
| Design tool | KiCad 10, replacing EasyEDA Pro. |
| Relay output | Mains-capable (230 VAC), with reinforced insulation to the low-voltage side. A board built to that is also correct for 24 V and signal-level use. |

## Ratings to print on the board

| Terminal | Rating |
|---|---|
| Relay contact | 250 V~ 8 A resistive, 2 A inductive; 30 V⎓ 8 A. External fuse 8 A T or 10 A breaker required. |
| POW+ | 12–24 V⎓ nominal, 30 V max |
| 5V | 4.75–5.25 V⎓ |
| EXT | 3.3–24 V⎓ input |

The 8 A figure is a design target below the relay rating; it must be confirmed against the
datasheet of the relay finally chosen. The silkscreen "MAX 15A NC" of rev 1.3 has no datasheet
basis and must not be carried over.

## Changes by block

LCSC numbers are given where the review confirmed them; all part numbers and stock must be
checked again when ordering.

### 1. Relay output and mains insulation

| # | Change | Reason |
|---|---|---|
| 1.1 | Relay with reinforced insulation and a 5 V coil: Hongfa HF115F-H/005-1ZS3 class (5 kV coil to contact, 10 mm creepage, 100 Ω coil, 50 mA), or an equivalent with ≥ 8 mm creepage and a changeover contact. | SRD-03VDC-SL-C gives 1500 VAC and no published creepage: basic insulation only. Its common pin sits 3.4–3.9 mm from the coil pins, so no layout can fix it. |
| 1.2 | Coil fed from the 5 V rail, switched on the low side by an N-MOSFET (AO3400A class; 100 Ω gate resistor, 100 kΩ gate pull-down). GPIO active **high**. | The 3 V coil on the 3.3 V rail had 0.04–0.24 V of pull-in margin when warm, and loaded the LDO with 120 mA. A pull-down keeps the relay off while the GPIO is high-impedance (reset, download mode, blank chip). |
| 1.3 | Coil clamp: 1N4148W in series with a 12 V zener (BZT52C12) across the coil. | A plain diode slows the release and lengthens the arc at the contacts. |
| 1.4 | ≥ 8 mm clearance and creepage between any mains copper (contact pins, terminal pins, tracks) and any other copper, on both layers, including the coil pins. Where the relay pinout makes that impossible on the surface, a milled slot **at least 1.0 mm wide** that the mains track does not route around. | Reinforced insulation at 230 V needs about 5.0 mm creepage and 5.5 mm clearance (overvoltage category III). These figures are from memory of IEC 60664-1 and must be checked in the standard. The rev 1.3 slot arms were 0.90–0.95 mm wide and the common track left through the open side. |
| 1.5 | ≥ 3.0 mm between NO, COM and NC copper. Terminal block with 7.5 mm or 7.62 mm pitch for the relay output, of a different colour or keying from the power terminal block. | Rev 1.3 had 2.48 mm between the open-contact nets (5.0 mm pitch). Two identical blocks 20 mm apart invite a wiring mistake. |
| 1.6 | Mains tracks ≥ 3.0 mm wide in 2 oz copper, on both layers with stitching vias where they do not cross the insulation gap. | 2.54 mm in 2 oz rises 18 K at 10 A (IPC-2221). |
| 1.7 | No mounting hole, test point or low-voltage part inside the mains zone. No copper on either layer under the relay between coil and contact pins. | — |
| 1.8 | Footprint for an RC snubber or varistor across the load terminals (not fitted by default). | Contactor coils and motors. |
| 1.9 | Second, signal-level output for interlock inputs: PhotoMOS (AQY212 class) or a gold-contact signal relay, on its own 2-pin terminal. | Power contacts are unreliable at the few mA of an interlock or E-stop input. |

### 2. Power input and 5 V rail

| # | Change | Reason |
|---|---|---|
| 2.1 | POW+ input chain: terminal → fuse or PTC (0.5 A, 60 V) → reverse diode rated 60 V (SS36 class) → TVS SMBJ28A → buck. | Rev 1.3 had no fuse and no TVS. The buck's absolute maximum is 45 V and the SS34 is rated 40 V, so "MAX 40 Vdc" left no margin on a 24 V rail shared with steppers and heaters. |
| 2.2 | Buck U4 (TP6841S6-A kept): ceramic input 2 × 10 µF/50 V X5R 1206 (C13585) next to VIN and GND; ceramic output 22 µF/25 V X5R 1206 (C12891). One electrolytic may stay on the input as a hot-plug damper. | The datasheet requires ceramic capacitors. The 22 µF electrolytics saw 0.14–0.33 A rms ripple against a rating of about 46 mA. |
| 2.3 | EN divider: 100 kΩ to VIN, 24 kΩ to GND (start at about 6.7 V). | Below about 6 V the buck runs at maximum duty and the 5 V rail sags. |
| 2.4 | USB VBUS → 0.5–0.75 A PTC → ideal-diode IC with reverse blocking and soft start (LM66100 or MAX40200 class) → 5 V rail. 100 nF at the ESD device VBUS pin, 1–4.7 µF at the connector. | The Schottky dropped 0.4 V in front of an LDO which needs 1.1 V, leaked back onto VBUS when warm, and left 45–65 µF to be hard-started against the 10 µF USB limit. |
| 2.5 | Same ideal-diode part on the buck output and on the 5 V terminal; solder jumper J3 (JP3) removed. | With J3 closed, a PC on USB fed the machine's 5 V rail without a fuse, and the buck was paralleled with the external supply. |
| 2.6 | TVS SMBJ5.0A class on the 5 V terminal. | Wire leaving the enclosure. |

### 3. 3.3 V rail

| # | Change | Reason |
|---|---|---|
| 3.1 | LDO with ≤ 0.5 V dropout, stable with ceramic capacitors, ≥ 800 mA: TLV1117LV33 class (SOT-223, pin compatible; input 5.5 V max). | On a 4.4–4.75 V USB port the LD1117 output fell to 2.8–3.2 V during Wi-Fi transmission. |
| 3.2 | 22 µF + 100 nF at the module supply pin; 10 µF + 100 nF at the RFID header; output capacitors within 5 mm of the LDO. | Espressif's reference design uses 22 µF. Rev 1.3 had the LDO output capacitors 20 mm away. |
| 3.3 | Tab copper ≥ 150 mm² with vias to the other layer. | 8.7 mm² in rev 1.3. |
| 3.4 | Nothing but logic on 3.3 V: relay coil, LCD backlight and buzzer move to 5 V. | — |

### 4. ESP32-S3 and USB data

| # | Change | Reason |
|---|---|---|
| 4.1 | ESP32-S3-WROOM-1-N4. | See decisions. |
| 4.2 | 10 kΩ pull-up and 100 nF on IO0 and on the factory-defaults button (IO8). | Internal pull-ups only (about 45 kΩ) next to frequency inverters. |
| 4.3 | 0603 series footprints (0 Ω fitted) on D+ and D− near the module; C2/C3 footprints kept, not fitted. | Espressif's guideline. |
| 4.4 | ESD device within 3 mm of the USB-C connector. | 9.6 mm in rev 1.3. |
| 4.5 | Test pads for TXD0, RXD0 and GND; at least one GND test point reachable with the modules fitted. | No log path when USB is unusable; rev 1.3 had no GND test point and three test points under the RFID module. |

### 5. Peripherals

| # | Change | Reason |
|---|---|---|
| 5.1 | Buzzer: active 12 mm type fed from 5 V, low-side NPN (MMBT2222A class, 1 kΩ base resistor, 100 kΩ base pull-down), 1N4148W across the buzzer. Footprint accepting 6.5 mm and 7.6 mm pin pitch. | These buzzers are magnetic and draw about 30 mA: too much for a GPIO, and inductive. The firmware must drive this board with a DC level (`tone_hz = 0` in `conf/pins.hpp`), not the 4 kHz tone used for the passive part. |
| 5.2 | LCD: 74AHCT-family buffer at 5 V on RS, EN and D4–D7 (for example 74AHCT541, or two 74AHCT125). | ST7066U-based modules need 0.7 × VDD = 3.5 V for a logic high; only HD44780 and SPLC780 accept 2.2 V. |
| 5.3 | LCD backlight from 5 V through 47–100 Ω and a 2N7002 on a free GPIO (IO16 or IO17). | On 3.3 V the backlight is dim or dark depending on the module, and the firmware cannot switch it. |
| 5.4 | NeoPixel: D2 and J2 (JP2) removed, 100–220 Ω in series on DIN, 100 nF footprint at the LED. Data through a spare gate of the 5.2 buffer. | With D2 the LED supply fell to its 3.7 V minimum on USB power. |
| 5.5 | EXT input: optocoupler (EL817 class) with a series resistor for 3.3–24 V and an antiparallel diode; output to the GPIO with 10 kΩ pull-up and 100 nF. R13–R15 and J1 (JP1) removed. | The rev 1.3 divider did not guarantee a high at 3.3 V, exceeded the pin rating above about 5.4 V, and J1 (JP1) put the cable straight on the GPIO. |

### 6. Layout rules

| # | Rule |
|---|---|
| 6.1 | Ground pour on both layers, stitched; no signal bundle cutting the pour across the board. Continuous ground under the USB pair. |
| 6.2 | Design rules for 2 oz copper: track and gap at or above the manufacturer's 2 oz minimum (the 0.128 mm tracks of rev 1.3 are below it; check the current JLCPCB capability table). |
| 6.3 | Power tracks: 5 V, 3.3 V and POW+ ≥ 0.8 mm; the 3.3 V feed goes from the LDO to the module directly, not through the RFID header (107 mm of 0.254 mm track in rev 1.3). |
| 6.4 | Buck: input ceramic within 2 mm of VIN and GND on the same layer; FB routed away from the SW node and from under the inductor; feedback sensed at the output capacitor. |
| 6.5 | Wi-Fi antenna: no copper within 15 mm on either layer where the outline allows it, pour pulled back from the antenna end of the module, and the RFID module not overlapping the antenna. |
| 6.6 | RFID: no copper on either layer under the 30 × 30 mm coil of the RC522 module (82 % of it faced ground pour in rev 1.3). |
| 6.7 | LCD mounting holes clear of every pad by ≥ 2 mm (one was 0.47 mm from the USB shell pad). |
| 6.8 | Through-hole leads under the LCD module trimmed to ≤ 2 mm; nothing on the back of the LCD module may come closer than 8 mm to the mains joints. |

## Firmware consequences

- Relay pin becomes active high (`active_low = false` in the pin table).
- Buzzer driven by a DC level, backlight pin assigned.
- A new `PINS_xx` table and PlatformIO environment are needed, since rev 0.x/1.x boards keep
  `PINS_HARDWARE_REV0`.

## Checks before ordering

1. ERC and DRC clean in KiCad with the 2 oz rule set.
2. Mains-to-low-voltage distance measured on the Gerbers, both layers: ≥ 8 mm, or a slot ≥ 1.0 mm.
3. Insulation distances checked against the text of the applicable standard (IEC 62368-1 or
   IEC 61010-1), not against this document.
4. Relay datasheet: contact rating, coil-to-contact creepage and pick-up voltage at the 5 V rail minimum.
5. Every part number and footprint checked against the supplier's drawing.

## Checks on the first assembled board

1. 3.3 V rail on an oscilloscope during Wi-Fi transmission, on USB power and on 24 V.
2. Buck output ripple and temperature at full load.
3. Relay stays off through power-up, reset, flashing and brown-out.
4. USB enumeration on a hub port, and VBUS voltage with the board powered externally and USB unplugged.
5. RFID read distance and Wi-Fi signal level compared with a rev 1.3 board.

## KiCad migration

`../rev 1.3/kicad/` is rev 1.3 as a KiCad 10 project: schematic, board, and a project library
(`fabomatic`) for the symbols and footprints that the KiCad libraries do not have.
Open `FAB-O-MATIC-rev1.3.kicad_pro`. It is rev 1.3 **as built**: none of the changes of this
document is in it.

It was made with KiCad's own importer followed by `tools/epro_to_kicad.py`, which repairs what the
importer loses and is the place to read how to repeat the conversion. Its result was checked this way:

- The nets of the schematic and of the board hold the same pins: 57 components, 46 nets, plus the
  28 pins left open. KiCad's schematic parity check reports nothing.
- The bill of materials exported from the schematic lists the same parts, manufacturer and LCSC
  numbers as the EasyEDA project; test pads are excluded from it, as they were.
- The slot around the relay common pin and the two mounting holes are board cut-outs again (the
  importer had turned them into zones), and the shell of the USB connector is on GND.

The schematic was then redrawn the KiCad way, without changing a connection (the 74 nets hold the
same pins before and after, the board follows with "Update PCB" changes only: references, values,
net names, sheet paths, no copper):

- One sheet per function, as the blocks of the EasyEDA sheet: Connectors, Power, MCU, Machine
  control, User interface, Modules, plus Notes. The root page is the block diagram: nets between
  sheets are hierarchical labels and sheet pins, nets inside a sheet local labels. The EasyEDA net
  ports had all become global labels, which in KiCad mean "this net goes to every sheet".
- Rails are KiCad power symbols (`+3V3`, `+5V`, `VBUS`, `GND` from the `power` library); the net
  names `3V3` and `5V` became `+3V3` and `+5V`. A `PWR_FLAG` marks each net that is fed only through
  passive pins (a connector or a diode): `+5V`, `VBUS`, `GND`, `POW+` and the NeoPixel supply.
  `+3V3` needs none, as the regulator output drives it.
- KiCad's drawing sheet and title block on A4 pages (revision, date and company in the title block,
  `${REVISION}` and `${ISSUE_DATE}` in the board silkscreen); the EasyEDA frame symbol is gone.
- Values without the Ω sign (`100k`), generic values for generic parts (`TestPoint`, `SW_Push`,
  `Screw_Terminal_01x04`, the part number staying in the `MPN` field), 1.27 mm text.
- Reference designators with the IEEE 315 prefixes. The EasyEDA files, the BOM, the placement
  file of 2024 and the silkscreen of the boards ("Solder J1 if") use the old ones:

  | KiCad | EasyEDA | Part |
  |---|---|---|
  | J1 | USB1 | USB-C connector |
  | J2 | U9 | Power terminal block |
  | J3 | U8 | Machine terminal block |
  | J4 | P1 | RFID module header |
  | JP1, JP2, JP3 | J1, J2, J3 | Solder jumpers |
  | Q1 | U6 | MMBT3906 relay driver |
  | SW1, SW2, SW3 | KEY1, KEY2, KEY3 | CONFIG, BOOT, RESET buttons |
  | BZ1 | BUZZER1 | Buzzer |
  | D3 | LED1 | WS2812D NeoPixel |
  | TP1–TP5 | TEST1–TEST5 | Test pads |
  | TP6, TP7 | SPARE1, SPARE2 | Pads on IO17, IO16 |

Then the symbols, without changing a connection either (same nets, same pins; the board follows
with net names, fields and pad pin names only, no copper):

- KiCad's own symbols wherever their pin numbers match the footprints: resistors, capacitors,
  inductor, diodes, test points, solder jumpers, trimmer, buzzer, MMBT3906, terminal blocks,
  ESP32-S3-WROOM-1 and USBLC6-2SC6. The last three are wired with labels, as their pins do not
  fall where the EasyEDA ones were.
- The project library `fabomatic` keeps the eight parts that KiCad does not have or numbers
  differently: the LD1117 regulator (its tab is pad 4), the SRD-03VDC relay and the TSA063G60
  buttons (their pin numbers differ from the KiCad symbols), the USB-C connector, the WS2812D, the
  LCD and RFID modules and the TP6841 buck converter. Their pins now have real types (power input
  and output, input, output, bidirectional), so the ERC checks what drives what.
- Fields in KiCad's form: `MPN`, `Manufacturer` and `LCSC`, in English; the EasyEDA-only fields
  (supplier, LCSC part name, origin footprint, 3D model sizes) are gone.

ERC reports nothing. What DRC still reports is how rev 1.3 is laid out, and was left alone:

| Check | Count | What it is |
|---|---|---|
| DRC | 100 + 35 | The 0.128 mm tracks and 0.152 mm gap of the USB pair, against KiCad's default 0.2 mm (rule 6.2). |
| DRC | 14 | Copper about 0.4 mm from the board edge, against 0.5 mm. |
| DRC | 23 + 2 | Parts and test pads under the LCD and RFID modules, by design. |
| DRC | 41 | Silkscreen over pads, over the edge or smaller than 0.8 mm. |
| DRC | 1 | A via on SPARE3 which joins nothing on the bottom layer. |
| DRC | 9 | The ground pad of the ESP32 module is nine separate copper squares and no track or pour reaches them: they are grounded through the module only. A point for rev 2.0. |
| DRC | 9 | Footprints which differ from the library: the EasyEDA project has two footprints called `R0603`, and the LED was edited on the board. The board has the right ones; do not update them from the library. |

Limits of the conversion:

- **Not a manufacturing file.** KiCad filled the ground pours again, so the copper is not identical
  to the Gerbers of August 2024, which stay the reference for rev 1.3.
- The design rules are KiCad's defaults, not those of the EasyEDA project.
- The test pads and the RFID and LCD footprints keep the names EasyEDA gave them (`footprint_662d`,
  `footprint_17af`, `footprint_8a57`); there are no 3D models.
- The front panel (second board of the EasyEDA project) was not converted.
- The buttons and the relay keep passive pins, which is what they are.

### KiCad to do

The schematic and the symbol library now follow KiCad's conventions; the board still carries the
EasyEDA setup. What remains, in two groups.

Rev 1.3, without moving copper (the board stays the as-built record):

- [ ] **Net classes and track presets.** Only `Default` exists (0.2/0.2 mm) and the track-width
  and via lists are empty, which is where the 135 width and clearance findings come from. Add
  `USB` (0.2 mm track, 0.15 mm gap), `Power` (≥ 0.8 mm, rule 6.3) and `Mains` (≥ 2.5 mm),
  assigned by net pattern, plus a few track-width presets.
- [ ] **Stackup.** "Board requires >2oz copper" is only a note on Dwgs.User: set 1.6 mm and 70 µm
  copper in *Board Setup → Physical Stackup*, so it reaches the fabrication outputs.

Rev 2.0, with the new layout:

- [ ] **Mains distance as a DRC rule.** Rule 1.4 in a `.kicad_dru` file: clearance and creepage
  ≥ 8 mm between the `Mains` class and everything else, so DRC enforces it instead of a hand
  measurement on the Gerbers.
- [ ] **3D models.** The footprints point to `${KIPRJMOD}/EASYEDA_MODELS/*.step`, which does not
  exist. Stock footprints bring theirs (`${KICAD10_3DMODEL_DIR}`); embed or ship the STEP files of
  the custom ones.
- [ ] **Layer User.1.** It holds 216 polygons, EasyEDA's component outlines. Outlines belong on
  F.Fab/B.Fab and courtyards on F.CrtYd/B.CrtYd; part outlines on Dwgs.User and Edge.Cuts inside
  the LCD, RFID and USB footprints should move there too, except for real slots.
- [ ] **Footprints.** Stock footprints where they exist (resistors, capacitors, SOT-23, SOT-223,
  SMA, `Connector_USB:USB_C_Receptacle_XKB_U262-16XN-4BVC11`, the SRD relay); KLC-style names for
  the custom ones (`footprint_662d`, `footprint_17af`, `footprint_8a57`, the two different
  `R0603`). That also ends the 9 `lib_footprint_mismatch` findings.
- [ ] **Reference designators on silkscreen.** All 57 are hidden, at 0.686 mm: show them at
  1.0 mm / 0.15 mm, with a `${REFERENCE}` copy on the Fab layer for assembly drawings.
- [ ] **Zones and vias.** The pours are unnamed, have priorities 499/500, 0.1 mm clearance and
  0.127 mm minimum width. Name them (`GND_B`), use priorities 0/1 and 0.25–0.3 mm clearance; vias
  0.6/0.3 mm instead of 0.61/0.305 mm.
- [ ] **LCD and RFID courtyards.** They cover the whole module, hence the 23
  `pth_inside_courtyard` findings: draw the courtyard around the header and the module outline on
  Fab, or exempt the footprint from the courtyard check.
- [ ] **Front panel.** The second board of the EasyEDA project was not converted.
