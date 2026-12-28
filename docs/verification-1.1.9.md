# BathDoor-E73 1.1.9 battery sampling checks

Target hardware is the CR2032-powered E73-2G4M08S1C with the [REG1 filter](wiring.md#reg1-dcdc-requirements). This version changes [when and how VDD is sampled](operation.md#battery-sampling-in-119). It retains the existing Zigbee attributes, ZHA quirk, converter and polling intervals.

## Offline results

The generated configuration retains channels 11–26, Trust Center rejoin, the 200000 ms SDK rejoin timeout and OTA download resume.

- **T12.** Built with NCS 3.4.2 and Nordic Zigbee R23 c99ea1a. The build verified the signed image, OTA payload and partition bounds. Zigpy parsed version `0x01010900`. The manufacturer, image type, file size and SHA-512 matched the generated release index. The generated application and MCUboot device trees matched 1.1.8.
- **T11 and T11b.** The [offline integration tests](../tests/test_zha.py) passed with ZHA and zigpy 2.5.2 and zha-quirks 2.5.1. They cover voltage mapping, reporting, deferred writes and installed firmware refresh.
- **T14e and T14g, simulation only.** A local C harness used a mock clock, ADC and Zigbee stack. It checked the eight-sample buffer, sorting, midpoint rounding, high and low outliers, failed reads, a check-in before the five-second guard expired and a quiet reading before a normal check-in. It exercised join, rejoin, door events, polling expiry and 2,000 simulated OTA callbacks. Address and undefined behavior sanitizers reported no errors. ADC inputs were synthetic and the conversion stub used millivolts directly.

## Hardware checks pending

1. **T12, T03 and T08.** Upgrade a paired 1.1.8 unit and verify pairing, both contact states, saved TX power and the first refreshed voltage. Restore the network after a parent outage and check automatic rejoin with pairing closed.
2. **T11 and T14e.** On the target ZHA network compare the existing voltage entity and Power Configuration attribute over several hours. Exercise a queued setting with a quiet door and another with door activity. Verify delivery even when a voltage measurement is deferred.
3. **T14, T14a and T14g.** Compare 1.1.8 and 1.1.9 with the same cell, capacitor, TX setting and workload. On a bench build capture ADC timing, VDD and radio current together. Compare a quiet hour, a door change near the check-in and rejoin. Confirm the guard time, readings near a rounding threshold and average charge. HA history alone cannot locate a brief supply dip within a sample burst.

Applicable handbook rules at revision `26d7848` with local updates are ZB-PWR-001, ZB-RPT-001, ZB-REC-001 and ZB-OTA-001.
