# Bathroom door contact

This CR2032-powered Zigbee door sensor reports whether the bathroom door is open or closed and measures its battery voltage. An Ebyte E73-2G4M08S1C module runs as a sleepy end device. A Honeywell SM351LT senses the door magnet, and a single button controls pairing and factory reset.

Home Assistant can show the door state, battery voltage and estimated battery percentage using the [ZHA v2 quirk](zha/bath_door.py) or the [Zigbee2MQTT converter](zigbee2mqtt/bath-door.mjs). The sensor retains its pairing across battery changes and supports signed over-the-air updates.

Firmware 1.1.6 polls its parent once a minute when idle. [Tap once before sending commands](docs/operation.md#send-commands-to-a-sleeping-sensor) or starting an update. Door changes still trigger immediate reports. [Transmit power](docs/operation.md#adjust-transmit-power-in-zha) defaults to 0 dBm.

- [Hardware and wiring](docs/wiring.md)
- [Build, flash and update the firmware](docs/firmware.md)
- [Pair, reset and check the sensor](docs/operation.md)
