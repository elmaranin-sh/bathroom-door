# Bathroom door contact

This battery-oriented Zigbee end device reports whether the bathroom door is open or closed. It uses an Ebyte E73-2G4M08S1C (nRF52840) and a Honeywell SM351LT omnipolar magnetoresistive switch. Zigbee2MQTT exposes the state as `contact` to Home Assistant. The sensor reads the door position at startup and updates it on both GPIO edges.

## Wire the prototype

Use a regulated 3.3 V rail and common ground. This board definition targets the bare E73 in normal-voltage mode with the internal low-frequency RC oscillator. For a carrier with its own power circuit, follow the carrier schematic.

| Connection | Wire to |
| --- | --- |
| E73 VCC (19) and VDH (23) | 3.3 V in normal-voltage mode |
| E73 ground pads | Ground |
| SM351LT pin 1 (VCC) | The same 3.3 V rail |
| SM351LT pin 2 (OUTPUT) | E73 pad 20, P0.12 |
| SM351LT pin 3 (GND) | Ground |
| SWD probe | SWDIO to pad 37, SWCLK to pad 39, VTref to target 3.3 V and GND to target GND |

The SM351LT has a push-pull output. The firmware leaves the GPIO pull resistors off. Mount the magnet so its field runs parallel to the sensor's sensitive axis when the door closes. Either magnetic pole works. The output goes low near the magnet, which the converter reports as `contact: true` (closed). Moving it away gives `contact: false` (open). Check both positions before fixing the magnet in place. [Ebyte module pinout](https://www.ebyte.com/product/444.html) · [Honeywell SM351LT datasheet and mounting diagrams](https://automation.honeywell.com/us/en/products/sensing-solutions/sensors/magnetic-sensors/nanopower-series-magnetoresistive-sensor-ic)

## Build

Open an nRF Connect SDK **v3.4.2** terminal with the matching toolchain. Work from this repository's root. A fresh checkout needs the pinned Nordic Zigbee add-on:

```sh
git clone https://github.com/nrfconnect/ncs-zigbee.git deps/ncs-zigbee
git -C deps/ncs-zigbee checkout --detach c99ea1a3f65235045579ff57452497d386925b5d
```

The bootloader trusts the public key from this project's ECDSA P-256 signing key. Keep a backup of the private key for future updates. For boards already provisioned, restore the original key. For a new installation, these commands generate the key once and build the firmware:

```sh
umask 077
mkdir -p .keys
test -e .keys/door.pem || python3 "$ZEPHYR_BASE/../bootloader/mcuboot/scripts/imgtool.py" keygen -t ecdsa-p256 -k .keys/door.pem
python3 build.py
```

The script verifies the signature and checks that the OTA package contains the signed image. It reuses `build/` and puts the current deliverables in `dist/`. The custom board definition is under [boards/ebyte/bath_door_e73](boards/ebyte/bath_door_e73).

## Install and pair

1. On a new module, connect a 3.3 V SWD probe and program **dist/install.hex**. It contains MCUboot and the signed application. For example, start J-Link Commander with `JLinkExe -device nRF52840_xxAA -if SWD -speed 4000 -autoconnect 1`, then run `loadfile dist/install.hex`, `r`, `g` and `exit`.
2. Load [bath-door.mjs](zigbee2mqtt/bath-door.mjs) in Zigbee2MQTT under **Settings → Dev console → External converters**. Alternatively, copy it into the Zigbee2MQTT data directory under `external_converters/` and restart Zigbee2MQTT.
3. Enable **Permit join** and power on or reset the sensor. On its first boot it searches for an open network. A paired sensor retains its network in flash and rejoins on startup. Look for model **BathDoor-E73**.
4. Open **Exposes**. Verify that opening and closing the door change the contact state and that a reboot with the door already open still reports open. Endpoint 1 serves the Basic and Binary Input clusters. Endpoint 2 is the OTA client.

## Update over Zigbee

Increment the patch, minor or major number in [VERSION](VERSION), then run `python3 build.py` with the original key. Each version component fits in one byte. Manufacturer code `0xFFF1` and image type `0x4244` identify this DIY image. The water meter uses a different image type.

For a local test, copy `dist/index.json` and its matching `.zigbee` file next to Zigbee2MQTT's configuration file. Leave the firmware filename intact and select that index on the device's OTA page. For a shared release, upload the signed `.zigbee` to the door project's release, then add its index entry with the full version-specific download URL to the [shared OTA index](https://github.com/Elmaranin/zigbee-ota-index). Zigbee2MQTT can then check for updates using the existing global index URL.

MCUboot and both image slots fit in the module's 1 MiB internal flash. The primary slot has 448 KiB and the download slot has 444 KiB. MCUboot uses the extra 4 KiB sector to swap images. The Zigbee network data and download settings live beyond both slots. A trial firmware confirms itself after joining the network. On the bench, install version A over SWD, upgrade to a higher version B over Zigbee, and verify the contact, firmware ID and pairing after reboot before mounting the sensor.
