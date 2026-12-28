# Bathroom door contact

This CR2032-powered Zigbee door sensor reports whether the bathroom door is open or closed and measures its battery voltage. An Ebyte E73-2G4M08S1C module runs as a sleepy end device. A Honeywell SM351LT senses the door magnet, and a single button controls pairing and factory reset.

Home Assistant can show the door state, battery voltage and estimated battery percentage using the [ZHA v2 quirk](zha/bath_door.py) or the [Zigbee2MQTT converter](zigbee2mqtt/bath-door.mjs). The sensor retains its pairing across battery changes and supports signed over-the-air updates.

Firmware 1.1.7 enables the nRF52840 REG1 DC/DC converter to reduce current during radio activity. **Check the [E73 power circuit](docs/wiring.md#reg1-dcdc-requirements) before updating.** The module must have the REG1 filter fitted.

Firmware 1.1.9 [filters battery readings](docs/operation.md#battery-sampling-in-119) using eight samples and defers measurements during fast polling. The existing voltage graph and ZHA quirk continue to work.

Firmware 1.1.8 or later and the updated ZHA quirk let you [change transmit power remotely](docs/operation.md#adjust-transmit-power-in-zha). Set it once in Home Assistant. The sensor accepts the queued change at the next door event or automatic hourly check-in. It keeps polling its parent once a minute when idle. [How receive windows work](docs/operation.md#send-commands-to-a-sleeping-sensor)

- [Hardware and wiring](docs/wiring.md)
- [Build, flash and update the firmware](docs/firmware.md)
- [Pair, reset and check the sensor](docs/operation.md)
