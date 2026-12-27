# BathDoor-E73 1.1.7 DC/DC checks

Release `v1.1.7` targets the CR2032-powered E73-2G4M08S1C sleepy end device on `bath_door_e73/nrf52840`. It requires the [REG1 filter and normal-voltage wiring](wiring.md#reg1-dcdc-requirements). The schematic shows the filter. The installed module revision has not been inspected.

## Offline results

Built with NCS 3.4.2, Zephyr 9133dab6b066 and Nordic Zigbee R23 c99ea1a. Checks use handbook 8baa3ec with local updates. The generated application configuration retains channels 11–26, Trust Center rejoin, the 200000 ms SDK rejoin timeout and OTA download resume.

- **T14 build check passed.** Compared with 1.1.6, only REG1 changed in the generated device trees for the application and MCUboot. In both 1.1.7 ELFs, `nordicsemi_nrf52_init` writes 1 to POWER.DCDCEN (0x40000578) and leaves DCDCEN0 (0x40000580) disabled. The 1.1.6 startup routines omitted this write. [Zephyr startup code](https://github.com/nrfconnect/sdk-zephyr/blob/9133dab6b066f9d43a04aa6f645473f499d97522/soc/nordic/nrf52/soc.c#L35-L42)
- **T12 packaging passed.** The build verified the signed image, OTA payload, version and partition bounds. Zigpy parsed 0x01010700. The manufacturer, image type, size and SHA-512 matched the release index.
- **T11 host tests passed.** ZHA and zigpy 2.5.2 with zha-quirks 2.5.1 passed discovery, reporting, diagnostics, signed transmit power writes and firmware refresh. The 1.1.6 quirk and converter are unchanged. The polling simulation also passed join, rejoin, tap, contact, OTA and retry checks.

## Hardware checks pending

1. **T12 and T02.** Upgrade a paired 1.1.6 sensor on stable power. Tap once before starting. Check installed version, retained pairing and TX power, reports in both door positions and another reboot. Test interruption, resume and rollback on a bench unit. An OTA upgrade retains the earlier MCUboot. Test a fresh SWD installation separately.
2. **T14 and T14b.** After application startup, check MAINREGSTATUS for normal mode, DCDCEN for 1 and DCDCEN0 for 0. Disconnect SWD before measuring. Compare 1.1.6 and 1.1.7 at the same TX setting, supply, capacitance, radio placement and door workload. Measure VDD across pads 19 and 21, peak current, charge per delivered report and average current over idle and active periods. Repeat with a fresh CR2032. Battery life and any reduction in resets remain unmeasured.
3. **T03, T08 and T11.** With pairing closed, repeat parent loss, offline door changes and automatic recovery on the MG24 network. Check that ZHA receives the final door state, that idle polling resumes and that a short tap allows a live read. Verify intentional leave separately on a test device.

Applicable handbook rules are ZB-PWR-001, ZB-OTA-001, ZB-REC-001, ZB-RPT-001 and ZB-NVM-001.
