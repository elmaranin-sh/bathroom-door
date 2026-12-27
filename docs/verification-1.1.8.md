# BathDoor-E73 1.1.8 deferred control checks

The updated [ZHA quirk](../zha/bath_door.py) queues transmit power changes in HA. The device keeps its 60-second idle poll and [REG1 hardware requirement](wiring.md#reg1-dcdc-requirements). See [operation](operation.md#adjust-transmit-power-in-zha) for installation and queue status.

## Offline results

Target board `bath_door_e73/nrf52840` uses the E73-2G4M08S1C. Checks follow Zigbee handbook `8baa3ec` with local updates. The generated configuration retains channels 11–26, Trust Center rejoin, the 200000 ms SDK rejoin timeout and OTA download resume.

- **T11, T11a and T11b.** [The ZHA tests](../tests/test_zha.py) passed on Python 3.13 with ZHA and zigpy 2.5.2 and zha-quirks 2.5.1. They use simulated Zigbee traffic. Checks cover cached interviews, entity identity, signed writes, door changes, repeated hourly check-ins, replacing a pending or in-flight request, missing replies, rejection, expiry, OTA suppression, local restore and entity removal. The last reported value survives a write acknowledgement without readback.
- **T14e.** A local C simulation with a mock clock exercised a quiet hourly sample with an ADC failure, door events, return to idle, reconnect, offline restore and 2,000 OTA callbacks. A second simulation checked the check-in payload, the 15-second restore guard, power validation, channel application and persistence failures. These simulations stubbed the radio and scheduler.
- **T12.** Built with NCS 3.4.2 and Nordic Zigbee R23 c99ea1a. The signed image, partition checks and OTA payload passed. Zigpy parsed version `0x01010800` and the file size, manufacturer, image type and SHA-512 matched the release index. The compiled check-in uses endpoint 1, cluster `0xFC44`, manufacturer `0xFFF1` and a uint8 report for attribute 3. The sender uses the existing cluster binding.

Run the integration tests from the project root with

```sh
uv run --no-project --python 3.13 --with zha==2.5.2 --with zigpy==2.5.2 --with zha-quirks==2.5.1 python -B tests/test_zha.py
```

## Hardware checks pending

1. **T12 and T11.** Upgrade a paired 1.1.7 unit remotely with hourly uptime reports already working. Keep the existing binding. Verify the installed version, retained pairing and TX setting, incoming attribute 3 and a single transmit power entity. Check interruption, resume and rollback on a spare unit.
2. **T11a, T11b and T14e.** After two minutes of inactivity, queue two different levels without touching the unit. Leave the door closed through the next hourly sample. Verify only the last choice is sent, compare the state attributes with a fresh read and confirm persistence on reboot. Repeat with a door change, a lost reply and an HA restart. Capture poll and delivery timing through both coordinator and router parents.
3. **T03 and T08.** Disconnect the parent, change the door position, then restore the network with pairing closed. Verify automatic rejoin, final contact and delivery of a still-pending command. On a bench unit test emergency restore during an in-flight write and during an outage. Confirm that a received restore clears the queue. Check intentional reset separately.
4. **T14 and T14b.** Measure charge with SWD disconnected under the same idle and door workload as 1.1.7. Include an extra hourly report and two-second polls for 8 to roughly 23 seconds after isolated events. Check voltage dips during writes and OTA. Battery life remains unmeasured.

Applicable handbook rules are ZB-PWR-001, ZB-RPT-001, ZB-REC-001, ZB-OTA-001, ZB-RST-001 and ZB-NVM-001.
