# Hardware and wiring

Use one 3 V CR2032 in a holder, a bare Ebyte E73-2G4M08S1C, a Honeywell SM351LT, a magnet and a normally open momentary pushbutton. A similar single 3 V primary cell, such as a CR2450 with its matching holder, uses the same wiring.

## Power and signal connections

Remove the cell while soldering. The numbers below are **module pads** and **sensor package pins**. Use the module drawing in section 3 to identify pad 1 before wiring. [Ebyte module manual](E73-2G4M08S1C_UserManual_EN_v2.4.pdf)

| Connection | Wire together |
| --- | --- |
| Battery positive | Holder +, E73 pad 19 (VDD), E73 pad 23 (VDH), SM351LT pin 1 (VCC) |
| Ground | Holder −, E73 pads 5, 21 and 24, SM351LT pin 3 (GND), one button terminal |
| Door contact | SM351LT pin 2 (OUTPUT) to E73 pad 30 (P0.17) |
| Pair/reset button | Other button terminal to E73 pad 34 (P0.22) |
| Supply bypass | Place a 100 nF ceramic capacitor across the sensor supply pins and a low-leakage bulk capacitor near the E73 supply pads. Check the rail during radio activity when sizing the bulk capacitor. |

Joining pads 19 and 23 selects normal-voltage mode. The ADC measures VDD internally, so the cell needs no sense wire or voltage divider. A carrier with a regulator will report the regulator output. This direct connection accepts up to 3.6 V. A rechargeable LIR2032 can exceed that limit. Leave pad 27 (USB VBUS) unconnected. The firmware uses the internal low-frequency oscillator. [Nordic power supply specification](https://docs.nordicsemi.com/r/bundle/ps_nrf52840/page/power.html)

The SM351LT drives P0.17 directly. The button uses the internal pull-up on P0.22 and grounds the input when pressed. On a four-leg tactile switch, use a meter to find two legs that connect only while pressed.

When testing without the SM351LT, hold pad 30 high through 47 kΩ to pad 19 and use a temporary switch to pad 21 to simulate a closed door. Remove the cell and temporary test wiring before fitting the sensor. A 330 Ω battery test resistor left between pads 19 and 30 could draw about 8 mA at 2.7 V when the magnet pulls the output low. This exceeds the [SM351LT absolute maximum output current of 5 mA](https://prod-edam.honeywell.com/content/dam/honeywell-edam/sps/siot/en-us/products/sensors/magnetic-sensors/omnipolar-position-sensor-ics/nanopower-series/documents/sps-siot-nanopower-series-datasheet-50095501-c-en-ciid-149711.pdf#page=3).

## REG1 DC/DC requirements

Firmware 1.1.7 enables the nRF52840 REG1 DC/DC converter. The [E73-2G4M08S1C v2.4 schematic](E73-2G4M08S1C_UserManual_EN_v2.4.pdf#page=9) shows L1 and L2 on the module between DCC and DEC4. Confirm that your module revision includes this filter before installing 1.1.7 or later. If the parts are missing or the module is unverified, stay on 1.1.6. [Nordic warns](https://docs.nordicsemi.com/r/bundle/ps_nrf52840/page/power.html) that enabling DC/DC without the filter can prevent operation and debug access.

Keep pads 19 and 23 connected to the same cell. This bypasses REG0. Leave pad 25 (DCCH) unconnected. Keep the supply bypass capacitors in place. The 100 µF capacitor across the supply helps with transients and cannot replace the REG1 filter.

## SWD programming header

| Probe signal | E73 connection |
| --- | --- |
| SWDIO | Pad 37 (SWD) |
| SWCLK | Pad 39 (SWC) |
| VTref | Target supply at pad 19 |
| GND | Target ground |

VTref senses the target voltage. Use one power source at a time. If the probe or a bench supply powers the board, remove the primary cell first and set the target supply to 3.0 V.

## Magnet placement

Mount the sensor on the frame and the magnet on the moving door. Start with the magnet and sensor in the same plane. Either pole can face the sensor. Move the door slowly through its travel before fastening either part. The contact should close once as the magnet approaches and stay closed when the door latches. An offset magnet can produce an extra transition. Figures 2 and 5 show the alignment and SOT-23 pin orientation. [Honeywell SM351LT datasheet](https://prod-edam.honeywell.com/content/dam/honeywell-edam/sps/siot/en-us/products/sensors/magnetic-sensors/omnipolar-position-sensor-ics/nanopower-series/documents/sps-siot-nanopower-series-datasheet-50095501-c-en-ciid-149711.pdf)
