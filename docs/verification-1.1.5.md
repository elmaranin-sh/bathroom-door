# BathDoor-E73 1.1.5 verification

Local working tree based on `ca3767c`, board `bath_door_e73/nrf52840`, E73-2G4M08S1C sleepy end device, NCS v3.4.2, Nordic Zigbee add-on `c99ea1a`, handbook `bbe3fb2` with local updates. The generated configuration selects channels 11–26, the nRF watchdog and reset-cause drivers, reset on fatal error and NVS settings. No regulator change.

## Offline results

| Checks | Result |
|---|---|
| T12 build and packaging | `python3 build.py` passed signature, payload and partition checks. Zigpy's local Z2M provider loaded the index, verified the checksum and parsed image `0x01010500`. |
| T11 ZHA | `python3.13 tests/test_zha.py` with zha 2.5.2, zigpy 2.5.2 and zha-quirks 2.5.1 passed cached and fresh discovery, model isolation, signed writes, reporting configuration, diagnostic values, polarity and voltage conversion. |
| T02, T07, T11a, T13 host simulation | Temporary C harnesses with mocked hardware and stack calls passed startup retry and cleanup, watchdog feed gating, all signed-byte inputs, channel sequencing, interrupted change, failed persistence, triple tap and reset. |
| T04, T07a, T08 host simulation | Simulated immediate failures continued through 24 hours. A retryable leave allowed a door-triggered attempt. A lone no-active-links signal with the joined flag still set produced no application retry. Actual stack follow-up on the device is unknown. |

## Hardware checks pending

Use the paired MG24 with ZHA. Record uptime, reset reason, door state and last-seen time before and after each test. Before pairing, use SWD breakpoints at main, `door_power_ready`, `health_check` and `zboss_signal_handler` if needed. The watchdog pauses when halted by the debugger. Disconnect the probe for current measurements.

1. **T01, T02, T11, T11a, T12.** Upgrade a paired 1.1.4 device on a stable supply. Verify pairing, OTA confirmation, reporting after reconfiguration and HA restart. Check a fresh interview separately. Read back 0, −4 and −8 dBm, test the upper limits on a suitable bench supply and reject +3 dBm over ZCL. Measure actual radio changes. Power-cycle after a completed write. Test interrupted OTA, rollback and power-setting retention on a bench unit.
2. **T03–T09, T13, T15.** Keep joining closed during recovery. Check both contact states after an outage, alternate-parent recovery and prolonged loss. Verify that triple tap restores 0 dBm with pairing intact. Confirm that only a deliberate five-second reset clears pairing. On a test build, suppress the health callback and verify watchdog reset about 60 seconds after the last feed, then rejoin and a fresh report. Repeat with a responsive stack and no coordinator to check for spurious resets.
3. **T14.** Compare regulated power, 2.86 V through 47 Ω with 100 µF at the load, and a fresh CR2032 in its holder. Use one supply at a time. Compare 0 and −4 dBm with the same magnet sequence, polling and topology. Capture module VDD, dip duration, average sleep current, scans and contact delivery. Run past the earlier failure interval. Check uptime during the run, including after any apparent outage.

The user observed 20 minutes of availability on the resistor setup with minima near 2.5 V at idle and 1.7 V during switching. Without the capacitor the unit failed to start. This predates 1.1.5. The dip width, cause of the idle pulses and reset history were unknown.

Affected handbook rules are ZB-COM-001, ZB-REC-001, ZB-NVM-001, ZB-PWR-001, ZB-RF-001, ZB-RPT-001, ZB-RST-001, ZB-OTA-001 and ZB-LOG-001. T10 applies to routers only.
