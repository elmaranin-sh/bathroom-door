# Bathroom door contact

This CR2032-powered Zigbee door sensor reports whether the bathroom door is open or closed and measures its battery voltage. An Ebyte E73-2G4M08S1C module runs as a sleepy end device. A Honeywell SM351LT senses the door magnet, and a single button controls pairing and factory reset.

Zigbee2MQTT exposes the contact state, battery voltage and estimated battery percentage to Home Assistant. The sensor retains its pairing across battery changes and supports signed over-the-air updates.

- [Hardware and wiring](docs/wiring.md)
- [Build, flash and update the firmware](docs/firmware.md)
- [Pair, reset and check the sensor](docs/operation.md)
