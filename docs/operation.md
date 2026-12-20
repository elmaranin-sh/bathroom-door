# Pairing and operation

## Install the Zigbee2MQTT converter

1. In Zigbee2MQTT's `configuration.yaml`, set `enable_external_js: true` under `advanced`.
2. Create an `external_converters` folder next to that file and copy `bath-door.mjs` into it. Restart Zigbee2MQTT. [Device converter](../zigbee2mqtt/bath-door.mjs) · [Zigbee2MQTT converter guide](https://www.zigbee2mqtt.io/advanced/more/external_converters.html)
3. If the sensor is already paired, open its device page and run **Reconfigure**. Check **Exposes** for `contact`, `voltage` and `battery`. The **Battery level** column updates when Zigbee2MQTT receives a fresh voltage reading. No firmware update or re-pairing is needed.

If you see `binary_input` or an error configuring `batteryPercentageRemaining`, check that Zigbee2MQTT loaded `bath-door.mjs`. The sensor reports voltage only.

## Join Zigbee2MQTT

1. Insert the cell and enable **Permit join** on your coordinator. Tap and release the sensor button. A factory-new sensor waits for this tap.
2. Wait for model **BathDoor-E73** to finish its interview. Close **Permit join** and open the device’s **Exposes** tab. If pairing fails, reopen **Permit join**, bring the sensor near its parent and tap again.

A paired sensor reconnects automatically after a battery change. A short tap while connected leaves the pairing intact.

## Read the measurements

| Zigbee2MQTT property | Meaning |
| --- | --- |
| `contact` | `true` when the magnet is near the sensor (door closed), `false` when it is away (door open) |
| `voltage` | Battery rail in millivolts, rounded to the nearest 100 mV. A reading of `3000` means 3.0 V. |
| `battery` | Estimated CR2032 charge in percent. The converter uses the `3V_2100` curve, which maps 2500 mV to 8%. The 100 mV resolution can cause large jumps in the estimate. |

Home Assistant shows the **Contact** entity as **Open** (`on`) when Zigbee2MQTT reports `contact: false`, and **Closed** (`off`) when it reports `contact: true`.

Endpoint 1 serves the Basic, Binary Input and Power Configuration clusters. Endpoint 2 handles firmware updates. The firmware reads the contact at startup and when its input changes. It samples VDD on joining or reconnecting and once an hour while connected. Zigbee reports BatteryVoltage (cluster 0x0001, attribute 0x0020) in tenths of a volt. The converter requests reports for a one-step change, with a six-hour maximum interval for an unchanged reading.

## Factory reset

Hold the button continuously for at least **five seconds**, then release. The sensor leaves the network and clears its saved Zigbee settings. To join again, enable **Permit join** on the desired coordinator and make a separate short tap.

## Check the assembled sensor

1. Open and close the door and watch `contact` change in both directions. Remove and replace the battery with the door open. Verify that the sensor reconnects and reads open.
2. Compare `voltage` with a meter across pads 19 and 21. For a two-point bench check, remove the cell, power the sensor at 3.0 V, then power-cycle at 2.7 V. Expect readings near 3000 and 2700 mV after the respective reconnects.
3. If the device resets during pairing or OTA, check the voltage at the module during radio activity. To measure sleep current, disconnect the SWD probe and measure in series with the cell after pairing.
4. To check the button, leave **Permit join** open on a test network and perform the five-second reset. Verify that the sensor stays unpaired after release and joins on the next tap.
