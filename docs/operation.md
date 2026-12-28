# Pairing and operation

Choose the integration that manages your Zigbee network. Both use the same firmware.

## Send commands to a sleeping sensor

**For transmit power, set the value in ZHA and leave the sensor alone.** With firmware 1.1.8 or later and the [updated quirk](../zha/bath_door.py), the next door change or automatic hourly check-in triggers delivery. The sensor can stay behind a closed door. A missed check-in or a lost link can delay delivery.

The sensor polls its Zigbee parent every 60 seconds when idle. The parent can discard a command before that poll. These polls are invisible to the HA queue. Door changes still trigger immediate reporting after 10 ms of debounce. The hourly check-in runs even if the battery measurement is delayed or fails.

For a **live read**, **Reconfigure** or **OTA**, have the HA action ready and start it immediately after opening or closing the door. These actions run directly and can time out. On 1.1.8 or later a door change or hourly check-in switches polling to every two seconds for at least eight seconds. Joining or reconnecting opens a two-minute window. Incoming OTA traffic extends it. The next 15-second health check after expiry restores idle polling.

A short button tap is an emergency way to open a two-minute window or [retry during an outage](#recover-after-a-network-outage). Holding for five seconds resets pairing.

## Set up ZHA in Home Assistant

1. Copy [bath_door.py](../zha/bath_door.py) to `/config/custom_zha_quirks/bath_door.py`. Create the directory first. If you already have a custom quirks directory, use it and skip step 2.
2. Add the following setting to Home Assistant's `configuration.yaml`. Merge it into the existing `zha` section if you have one.

   ```yaml
   zha:
     custom_quirks_path: /config/custom_zha_quirks
   ```

3. Restart Home Assistant and [upgrade the paired sensor to 1.1.8 or later](firmware.md#update-over-zigbee). If ZHA already gets hourly uptime and door reports, keep the current pairing and configuration. If these reports are missing or uptime still reports every five minutes, open the device page and select **Reconfigure** immediately after a door change. This binds the diagnostic cluster and applies hourly reporting.
4. For a new sensor, start adding a device in ZHA, insert the battery and briefly tap the button. If the sensor is still paired to a different Zigbee network, [reset it](#factory-reset) before the short tap.

The v2 quirk matches manufacturer `DIY` and model `BathDoor-E73`. Check that the door entity shows **Closed** with the magnet nearby and **Open** when it moves away.

The **Installed firmware** diagnostic reads the version string from endpoint 1, Basic cluster, `sw_build_id` (0x4000). The separate **Firmware** entity on endpoint 2 tracks OTA updates. Its status can be **Unknown** even when the installed version is known.

The current quirk checks the OTA client's **installed** version when the diagnostic loads and when the sensor sends its version. If the versions disagree, ZHA reads the build string automatically and retries once after 15 seconds if needed. The diagnostic keeps its last reading if the sensor misses both requests. A later OTA version message can trigger another check. Available updates and downloads alone leave the displayed version unchanged.

The battery and voltage entities share one voltage report. ZHA estimates charge linearly from 0% at 2000 mV to 100% at 3000 mV. Each 100 mV step changes the estimate by 10 percentage points. Readings outside that range stay at 0% or 100%.

Voltage shows the measured supply in 100 mV steps. To check the last sample, open **Manage Zigbee device** and read `battery_voltage` (0x0020) in the Power Configuration cluster on endpoint 1. A value of `33` means 3300 mV. Reading this attribute returns the stored sample. ZHA requests a report on a 100 mV change with a one-minute minimum interval and a six-hour maximum interval. The HA graph can stay flat across several hourly samples.

### Battery sampling in 1.1.9

The firmware measures VDD before starting Zigbee and refreshes it after joining or reconnecting. Once an hour it normally samples before opening the receive window and sending the check-in. Each measurement uses the median of eight consecutive ADC readings, rounded to the nearest 100 mV. An ADC error leaves the previous value in place.

During fast polling or a transmit power change, the firmware defers the reading to a regular 15-second health check. It allows at least five seconds after returning to idle polling. This avoids measuring during known activity without adding a separate wake timer. Background traffic can still overlap the measurement, and a sustained voltage drop can affect the entire burst. Values near a rounding boundary can still alternate between adjacent steps.

Tested offline with ZHA 2.5.2, zigpy 2.5.2 and zha-quirks 2.5.1. The quirk requires `QuirkBuilder.adds_entity` and `QuirkBuilder.replaces_entity`.

## Adjust transmit power in ZHA

Use the [setup steps above](#set-up-zha-in-home-assistant). Firmware 1.1.5–1.1.7 has a best-effort immediate write path when the quirk recognizes the old build. Scheduled receive windows require 1.1.8 or later. The quirk supplies the control cluster even for cached 1.1.4 interviews.

On the ZHA device page, open **Configuration → Transmit power**. Choose **−8, −4, 0, +4 or +8 dBm**. The first boot defaults to **0 dBm**. Start there, then try −4 dBm while checking both open and close reports at the installed location. A weaker link may require more retries. The setting controls only the E73 transmitter. It leaves the coordinator and receiver unchanged.

The number shows the last value reported or read from the sensor. In **Developer Tools → States**, find the transmit power number and check `pending_dbm` and `delivery_status`. A new choice replaces an unsent one. The quirk keeps the request in memory for up to three hours. Restarting HA or unloading ZHA clears it.

| Status | Meaning |
|---|---|
| `idle` | No request since startup. |
| `queued` | Waiting for the next receive window. Delivery pauses during OTA. |
| `sending` | A write is in progress or awaiting confirmation. |
| `confirmed` | A fresh report or uncached read matched the request. |
| `rejected` | The sensor returned a write error. |
| `unconfirmed`, `expired` | Three attempts or the time limit elapsed. The write may have arrived. Check the next report before retrying. |
| `local_restore` | The sensor reported an emergency restore, clearing the queue. |

Change one step at a time. Confirmation verifies the exposed setting. The sensor saves it after applying all selected channels. Allow several seconds before removing power. If the link becomes unreliable, **three taps within two seconds** restore 0 dBm while retaining pairing.

## Check whether the sensor restarted

In **Manage Zigbee device**, select endpoint 1, cluster `door_control` (`0xFC44`, manufacturer `0xFFF1`). Use **Read attribute** on `uptime` twice at least 20 seconds apart. Two increasing values confirm the application and Zigbee read path were working during that interval. A lower value indicates a reboot. A timeout can also mean the sleepy sensor missed the request or lost its link.

| Attribute | Meaning |
|---|---|
| `tx_power` (0x0000) | Requested signed dBm setting. Actual RF output requires measurement. |
| `uptime` (0x0001) | Seconds since boot, refreshed locally every 15 seconds. ZHA normally receives an hourly report after configuration. |
| `reset_reason` (0x0002) | Last boot cause. **Watchdog** means a feed deadline was missed. **Software reset** can follow an update or a fatal error. **Power-on or brownout** means no specific reset flag was set. The nRF52840 cannot distinguish those two cases here. |
| `check_in` (0x0003) | Firmware 1.1.8 reports 1 for an hourly window, 2 for a long window and 0 for emergency restore. Only live reports signal a window. |

If reports stop, record the time, last uptime, any live reads and VDD at pads 19 and 21 before touching the button or battery. Wait at least a minute plus rejoin time. A battery removal changes the next reset indication. If uptime advances while contact reports are missing, check the signal at pad 30 and the Binary Input attribute directly.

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

Endpoint 1 serves Basic, Binary Input, Power Configuration and, from 1.1.5, the custom control cluster. The Zigbee2MQTT converter exposes contact, voltage and battery only. Endpoint 2 handles firmware updates. The firmware reads the contact at startup and when its input changes. Both integrations use the same [battery samples](#battery-sampling-in-119). Zigbee reports BatteryVoltage (cluster 0x0001, attribute 0x0020) in tenths of a volt. The converter requests reports for a one-step change, with a six-hour maximum interval for an unchanged reading.

## Factory reset

Hold the button continuously for at least **five seconds**, then release. The sensor leaves the network and clears its saved Zigbee settings. A successful reset also restores 0 dBm in 1.1.5. To join again, start adding a device in ZHA or enable **Permit join** in Zigbee2MQTT and make a separate short tap.

## Check the assembled sensor

1. Open and close the door and watch `contact` change in both directions. Remove and replace the battery with the door open. Verify that the sensor reconnects and reads open.
2. Compare `voltage` with a meter across pads 19 and 21. For a two-point bench check, remove the cell, power the sensor at 3.0 V, then power-cycle at 2.7 V. Expect readings near 3000 and 2700 mV after the respective reconnects.
3. If the device resets during pairing or OTA, check the voltage at the module during radio activity. To measure sleep current, disconnect the SWD probe and measure in series with the cell after pairing.
4. To check the button, leave **Permit join** open on a test network and perform the five-second reset. Verify that the sensor stays unpaired after release and joins on the next tap.
5. On a test network with the coordinator as the only parent, turn it off for at least 5 minutes after the sensor detects the outage. Restore it with **Permit join** off. Without touching the sensor, check that reports resume on the next retry. Repeat twice, once opening the door during the wait and once closing it. Verify the reported state after each rejoin.
