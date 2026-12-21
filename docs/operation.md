# Pairing and operation

Choose the integration that manages your Zigbee network. Both use the same firmware.

## Set up ZHA in Home Assistant

1. Copy [bath_door.py](../zha/bath_door.py) to `/config/custom_zha_quirks/bath_door.py`. Create the directory first. If you already have a custom quirks directory, use it and skip step 2.
2. Add the following setting to Home Assistant's `configuration.yaml`. Merge it into the existing `zha` section if you have one.

   ```yaml
   zha:
     custom_quirks_path: /config/custom_zha_quirks
   ```

3. Restart Home Assistant. For a sensor already on this ZHA network, open its device page and select **Reconfigure**.
4. For a new sensor, start adding a device in ZHA, insert the battery and briefly tap the button. If the sensor is still paired to a different Zigbee network, [reset it](#factory-reset) before the short tap.

The v2 quirk matches manufacturer `DIY` and model `BathDoor-E73`. Check that the door entity shows **Closed** with the magnet nearby and **Open** when it moves away.

The **Installed firmware** diagnostic reads the version string from endpoint 1, Basic cluster, `sw_build_id` (0x4000). The separate **Firmware** entity on endpoint 2 tracks OTA updates. Its status can be **Unknown** even when the installed version is known.

The battery and voltage entities share one voltage report. ZHA estimates charge linearly from 0% at 2000 mV to 100% at 3000 mV. Each 100 mV step changes the estimate by 10 percentage points. Readings outside that range stay at 0% or 100%.

Voltage shows the measured supply in 100 mV steps. To check the last sample, open **Manage Zigbee device** and read `battery_voltage` (0x0020) in the Power Configuration cluster on endpoint 1. A value of `33` means 3300 mV. Reading this attribute returns the stored sample. The sensor measures again on reconnect and once an hour.

Tested with ZHA 2.5.2 and zha-quirks 2.5.1. Older versions without `QuirkBuilder.replaces_entity` cannot load this quirk.

## Install the Zigbee2MQTT converter

1. In Zigbee2MQTT's `configuration.yaml`, set `enable_external_js: true` under `advanced`.
2. Create an `external_converters` folder next to that file and copy `bath-door.mjs` into it. Restart Zigbee2MQTT. [Device converter](../zigbee2mqtt/bath-door.mjs) · [Zigbee2MQTT converter guide](https://www.zigbee2mqtt.io/advanced/more/external_converters.html)
3. If the sensor is already paired, open its device page and run **Reconfigure**. Check **Exposes** for `contact`, `voltage` and `battery`. The **Battery level** column updates when Zigbee2MQTT receives a fresh voltage reading. No firmware update or re-pairing is needed.

If you see `binary_input` or an error configuring `batteryPercentageRemaining`, check that Zigbee2MQTT loaded `bath-door.mjs`. The sensor reports voltage only.

## Join Zigbee2MQTT

1. Insert the cell and enable **Permit join** on your coordinator. Tap and release the sensor button. A factory-new sensor waits for this tap.
2. Wait for model **BathDoor-E73** to finish its interview. Close **Permit join** and open the device’s **Exposes** tab. If pairing fails, reopen **Permit join**, bring the sensor near its parent and tap again.

A paired sensor reconnects automatically after a battery change. A short tap while connected leaves the pairing intact.

## Recover after a network outage

Starting with firmware 1.1.4, a paired sensor keeps trying to rejoin its saved network until it succeeds. Timing starts when the Zigbee stack reports a disconnection or a failed rejoin. The same schedule applies with ZHA and Zigbee2MQTT.

| Time disconnected | Automatic retries |
|---|---|
| First 3 minutes | Start after 1 second and double the wait after each failure |
| 3 to 30 minutes | Every minute |
| 30 minutes to 6 hours | Every 5 minutes |
| After 6 hours | Every 30 minutes indefinitely |

Opening or closing the door, or tapping the button briefly, starts a retry immediately if the sensor is waiting. An attempt already in progress continues. These actions preserve the elapsed outage time. Once the sensor rejoins, it reports the current door state and resets the retry schedule.

You can leave **Permit join** off. A factory-new or reset sensor still requires a button tap to start pairing.

## Read the Zigbee2MQTT measurements

| Zigbee2MQTT property | Meaning |
| --- | --- |
| `contact` | `true` when the magnet is near the sensor (door closed), `false` when it is away (door open) |
| `voltage` | Battery rail in millivolts, rounded to the nearest 100 mV. A reading of `3000` means 3.0 V. |
| `battery` | Estimated CR2032 charge in percent. The converter uses the `3V_2100` curve, which maps 2500 mV to 8%. The 100 mV resolution can cause large jumps in the estimate. |

Home Assistant shows the **Contact** entity as **Open** (`on`) when Zigbee2MQTT reports `contact: false`, and **Closed** (`off`) when it reports `contact: true`.

Endpoint 1 serves the Basic, Binary Input and Power Configuration clusters. Endpoint 2 handles firmware updates. The firmware reads the contact at startup and when its input changes. It samples VDD on joining or reconnecting and once an hour while connected. Zigbee reports BatteryVoltage (cluster 0x0001, attribute 0x0020) in tenths of a volt. The converter requests reports for a one-step change, with a six-hour maximum interval for an unchanged reading.

## Factory reset

Hold the button continuously for at least **five seconds**, then release. The sensor leaves the network and clears its saved Zigbee settings. To join again, start adding a device in ZHA or enable **Permit join** in Zigbee2MQTT and make a separate short tap.

## Check the assembled sensor

1. Open and close the door and watch `contact` change in both directions. Remove and replace the battery with the door open. Verify that the sensor reconnects and reads open.
2. Compare `voltage` with a meter across pads 19 and 21. For a two-point bench check, remove the cell, power the sensor at 3.0 V, then power-cycle at 2.7 V. Expect readings near 3000 and 2700 mV after the respective reconnects.
3. If the device resets during pairing or OTA, check the voltage at the module during radio activity. To measure sleep current, disconnect the SWD probe and measure in series with the cell after pairing.
4. To check the button, leave **Permit join** open on a test network and perform the five-second reset. Verify that the sensor stays unpaired after release and joins on the next tap.
5. On a test network with the coordinator as the only parent, turn it off for at least 5 minutes after the sensor detects the outage. Restore it with **Permit join** off. Without touching the sensor, check that reports resume on the next retry. Repeat twice, once opening the door during the wait and once closing it. Verify the reported state after each rejoin.
