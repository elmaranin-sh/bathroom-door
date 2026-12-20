# Build, flash and update the firmware

## Build

Open an nRF Connect SDK **v3.4.2** terminal with the matching toolchain. Run the following commands from the repository root. A fresh checkout needs the pinned Nordic Zigbee add-on.

```sh
git clone https://github.com/nrfconnect/ncs-zigbee.git deps/ncs-zigbee
git -C deps/ncs-zigbee checkout --detach c99ea1a3f65235045579ff57452497d386925b5d
```

MCUboot trusts the public key from the project's ECDSA P-256 signing key. For existing devices, restore the original private key to `.keys/door.pem`. For a new installation, generate it once and keep a backup.

```sh
umask 077
mkdir -p .keys
test -e .keys/door.pem || python3 "$ZEPHYR_BASE/../bootloader/mcuboot/scripts/imgtool.py" keygen -t ecdsa-p256 -k .keys/door.pem
python3 build.py
```

The build script verifies the signature, checks the OTA payload against the signed image and writes the installer and update files to `dist/`. The board definition selects the E73 pad assignments and flash partitions. [Board files](../boards/ebyte/bath_door_e73)

## Flash a new module

Connect the SWD probe and power the target as shown in the wiring guide. Program `dist/install.hex`, which contains MCUboot and the signed application. [SWD wiring](wiring.md#swd-programming-header)

Start J-Link Commander from the repository root.

```sh
JLinkExe -device nRF52840_xxAA -if SWD -speed 4000 -autoconnect 1
```

Run these commands at the J-Link prompt.

```text
loadfile dist/install.hex
r
g
exit
```

Disconnect the probe and switch to battery power. [Pairing and operation](operation.md)

## Update over Zigbee

Increment the patch, minor or major number and build with the original signing key. Each version component fits in one byte. Manufacturer code `0xFFF1` and image type `0x4244` identify the door sensor. [Firmware version](../VERSION)

### Configure ZHA

Merge the following into the existing top-level `zha` section of Home Assistant's `configuration.yaml`, keeping any custom quirk settings. Restart Home Assistant. The [shared OTA index](https://github.com/elmaranin-sh/zigbee-ota-index) tracks the latest release, so the URL stays the same across updates.

```yaml
zha:
  zigpy_config:
    ota:
      extra_providers:
        - type: z2m
          url: https://raw.githubusercontent.com/elmaranin-sh/zigbee-ota-index/main/index.json
```

Allow time for the sensor to query for updates. Open **Firmware** on the device page to install an available update. After it restarts, check **Installed firmware** and move the magnet to verify contact reports.

### Test a local build

For ZHA, copy `dist/zha-index.json` and the matching `.zigbee` file into `/config/zigbee_ota/`. Use `type: z2m_local` with `index_file: /config/zigbee_ota/zha-index.json` in place of the remote provider and URL above. Restart Home Assistant.

For Zigbee2MQTT, copy `dist/index.json` and its matching `.zigbee` file next to the Zigbee2MQTT configuration file. Keep the firmware filename intact and select that index on the device's OTA page.

### Publish a release

Use the tag `v<version>` matching the signed build. Attach `dist/release/index.json` as `index.json` and the matching `.zigbee` file with its original name to the latest GitHub release. The shared index reads the [latest release index](https://github.com/elmaranin-sh/bathroom-door/releases/latest/download/index.json) automatically. Each entry points to the exact release that produced the checksum.

After upgrading from 1.0, install the current converter, re-interview the device to discover its Power Configuration cluster, then run **Reconfigure** to bind voltage reporting.

MCUboot uses a 448 KiB primary slot and a 444 KiB download slot in the module's 1 MiB flash. The extra 4 KiB sector supports image swapping. Both slots end before the Zigbee network data and download settings. A trial firmware confirms itself after joining the network. Before mounting the sensor, test an OTA upgrade to a higher version and verify the firmware ID, pairing, contact and voltage after reboot.
