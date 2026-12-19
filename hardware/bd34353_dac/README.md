# BD34353 DAC board for MINUET DAP PICO (draft 0.1)

BD34353MWV のラインアウト DAC 基板です。MINUET DAP PICO と同じ 30 × 65 mm で、
DAP の下に重ねて J4（2×20）でつなぎます。

Status: schematic and a rough placement, **not routed, not built**. Made with
KiCad 7 file format (opens in KiCad 8/9/10).

## Files

| File | |
|---|---|
| `bd34353_dac.kicad_sch` | Schematic (one sheet, blocks joined by net labels) |
| `bd34353_dac.kicad_pcb` | Board: outline, 3 holes, J1, module, jack and DAC fixed; other parts placed roughly |
| `bd34353_dac.kicad_sym`, `bd34353_dac.pretty/` | Project parts: BD34353MWV (UQFN056V7070), TPS65131 module, PJ-3420-A-SMT |
| `tools/design.py` | The circuit as data (every part, value and pin net) |
| `tools/gen_*.py` | Write the library, the schematic and the board from `design.py` |

To regenerate (needs KiCad 7's Python `pcbnew` and the stock libraries):

```sh
python3 tools/gen_lib.py && python3 tools/gen_schematic.py && python3 tools/gen_pcb.py
```

Regenerating overwrites hand edits, so once the layout is worked on by hand,
edit the schematic in KiCad and use "Update PCB from Schematic" instead.

## Mechanics (from the MINUET DAP PICO board file, Rev 0.6 S02)

- Outline 30 × 65 mm, R3.5 corners. Coordinates are the same as in the MINUET
  board file (outline 100..130 × 60..125), so the two can be laid over each other.
- Holes M2.5 at (103.5, 63.5), (103.5, 121.5), (126.5, 121.5). The top-right hole
  is left out to make room for the module.
- J1: 2×20 socket on the top side, pin 1 at (104.77, 68.37), under the DAP's J4.
- U1 TPS65131 module: top side, under the DAP's battery XH connector,
  107.5..127.6 × 61..85.1, VIN pins towards the top edge.
- J2 jack: bottom side, at x = 122, the plug at the top edge (2 mm overhang).

## Circuit

- **Power**: SYS_SW (J1 2/4) → TPS65131 module (±12.1 V, always on).
  - LT3045 → +11 V and LT3094 → −11 V for the op amps.
  - LT3045 × 3 → 5 V for AVCC_L, AVCC_R and AVCC (reference), from +11 V.
  - LP5907-3.3 → DVDDIO. LP5907-1.5 × 2 → DVDD1 and DVDD2 (MCLK).
- **Power-up order** (datasheet): DVDDIO → DVDD → AVCC. The 5 V LDOs are enabled
  from +3V3 through 100k/100k + 1 µF (about 70 ms later). RESETB rises about
  0.15 s after +3V3.
- **DAC**: ROHM application circuit values. VREF 100 µF + 0.1 µF to AVCC_L/R (not GND).
  EXT_RES 910 Ω 0.1 %. ADDR1 = ADDR2 = L → I2C 0x1C (8-bit 38h).
- **I/V + filter**: ROHM Figure 51.
  - I/V: OPA1612, 1 kΩ // 1500 pF.
  - Differential MFB 2nd-order low-pass, gain 0.5.
  - About 1.94 Vrms at 0 dBFS.
- **Output and mute**: 330 Ω in series, then an MMBFJ112 from the output to GND.
  - The JFET is on (muted) when its gate is at 0 V. So the output is muted whenever
    −11 V or the control is gone.
  - Play only when SYS_SW has been good for 5.7 s (TPS3808, trip 3.03 V,
    CT = 1 µF) and DAC_MUTE (J1 32) is high.
  - DAC_MUTE is pulled high on this board, so Hi-Z from the DAP (the firmware now)
    = play. To mute from the DAP: fit R39 on the DAP and drive PCA9536 IO1 low.

## Open points

- **Placement**: rough, by function. Q1–Q4 are left beside the board.
  - The I/V and differential op amps are on the bottom side near the DAC.
  - Move them close to IOUT (pins 45/46 left, 25/26 right) when laying out.
- **Mute depth**: about 17–20 dB with 330 Ω and J112 (≤ 50 Ω). A larger series
  resistor mutes more but raises the output impedance.
- **MCLK and RESETB**: the datasheet wants MCLK running before RESETB is released.
  MCLK comes from the DAP's Si5351A, which this board cannot see.
  - If the DAC starts badly, RESETB needs a longer delay, or a pin from the DAP.
- **Firmware**: BD34353 answers at 0x1C–0x1F like the BD34352/BD34301, so the
  firmware will take it for a BD34352. It needs its own driver (Setting_P 35h–3Ah
  and the start-up sequence in datasheet Table 23).
- **ERC/DRC**: only checked in KiCad 7.
  - All 495 pin connections were checked against `design.py` through the
    exported netlist.
  - The pads and courtyards of the placed parts do not overlap.
  - Run ERC/DRC in KiCad 10.
- **Footprints**: the BD34353 land pattern is from datasheet p.61. The jack is
  copied from the AK4493 board. Check both against your library before ordering.
