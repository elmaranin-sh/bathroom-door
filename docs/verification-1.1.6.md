# BathDoor-E73 1.1.6 power checks

The reported unit with a CR2032 and a 100 µF electrolytic capacitor stopped responding after about two to three days. Reinserting the same cell restored operation for roughly another day. The installed version, actual capacity, current and cause of the interruption remain unknown. Reinsertion changes the supply contacts, restarts the application and triggers network restoration.

## Capture the next failure

1. Before touching the battery, save ZHA's last seen time, uptime history, last reset reason and contact state. Record which firmware and transmit power are in use. The hourly voltage sample can miss a short dip.
2. With the cell still installed, observe VDD across module pads 19 and 21 during a door change. Capture the minimum and duration with a scope if available. Check for an incoming report.
3. [Tap once](operation.md#send-commands-to-a-sleeping-sensor) and [read uptime twice](operation.md#check-whether-the-sensor-restarted) at least 20 seconds apart. Compare with the last known uptime and elapsed time. If the device answers, read Binary Input and the reset reason. Record whether the tap alone restored communication.
4. If uptime advances while the contact is stale, compare the input at pad 30, the raw attribute and the HA entity. A timeout alone cannot distinguish failed delivery from a power or firmware problem. If the cell must be reseated, record that separately from a test with a fresh cell.

## Offline results

Built for `bath_door_e73/nrf52840` with NCS 3.4.2 and Nordic R23 c99ea1a. The release tag is `v1.1.6`. Checks use handbook 8baa3ec with local updates. The generated configuration selects an end device, channels 11–26, precompiled ZBOSS, Trust Center rejoin and a 200000 ms SDK rejoin timeout. The application still handles saved-network retries.

- T12 packaging passed. The build checked signature, OTA payload, version and partition bounds. Zigpy 2.5.2 parsed 0x01010600 and the size and SHA-512 matched the ZHA index.
- T11 host tests passed with ZHA and zigpy 2.5.2 and zha-quirks 2.5.1. They checked the uptime reporting request for both cached and fresh interviews. The minimum interval is 60 seconds. The maximum interval and reportable change are both 3600 seconds.
- A temporary C harness with simulated time, inputs and stack calls checked startup alarm cancellation, join, saved boot, rejoin, expiry, contact changes, button gestures, extension across 2000 OTA callbacks and retry after leave. It checked requested intervals only.

## Hardware checks pending

- T01–T04, T08, T11, T14d–T14e. With the MG24 and then a router parent, verify actual polls after pairing, saved boot and recovery. Expect a two-second long poll for about two minutes, then 60 seconds when idle. Check HA reads inside and outside the window and immediate contact delivery. After ZHA reconfiguration, capture two consecutive unsolicited uptime reports about an hour apart while idle. Time parent loss detection separately from retry. Verify the final contact after an outage with joining closed.
- T12. Upgrade a paired 1.1.5 unit on stable power. Test a further OTA transfer lasting over two minutes, interruption, return to idle and resume. Verify version and retained settings.
- T14. Compare both builds at identical TX power, placement and door workload with the probe disconnected. Integrate current over many poll and report cycles, check for one-second wakeups and record rail dips and resets. Include the holder and capacitor in the measurement. Run past three days and then the 30-day target. The current budget in µA is usable mAh × 1000 / 720. For 100 mAh usable, target below 139 µA with margin for retries.

Handbook rules ZB-PWR-001, ZB-COM-001, ZB-REC-001, ZB-RPT-001 and ZB-OTA-001 apply. No battery lifetime or over-the-air delivery has been measured for this build.
