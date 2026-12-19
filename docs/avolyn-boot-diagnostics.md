# Reading Slate restart and Wi-Fi evidence

The Waveshare firmware 0.2.17-dev and headless firmware 0.2.9-dev record up to eight boot reasons, newest first. Read them through authenticated LAN status or the USB commands `GET_STATUS` and `WIFI_STATUS`. A startup makes a single write to a separate NVS namespace (`avolyn_diag`). Status requests and Wi-Fi events never write the history. A failed read or write leaves the device operational with `bootLogSaved` false and no history in its reply.

- `bootCount` counts recorded starts since the first successful history write or erasure. A reset before setup or a failed write can leave a gap. `bootReasons[0]` and `resetReason` both describe the current boot.
- Common ESP reset reasons are 1 for power-on, 3 for software restart, 4 for panic, 5 through 7 for watchdog resets, 8 for deep sleep wake and 9 for brownout. A power-on reason cannot identify the cause of an interruption. The board has no voltage or current measurement in this protocol. An abrupt cut may prevent any final message.
- `uptimeMs` wraps every 49.7 days. `lastWifiDropMs` records the most recent disconnect callback in this boot, including retry activity. `wifiDisconnectCount` counts these callbacks. `lastLinkLossMs` and `lastLinkLossReason` retain the first disconnect following the last successful IP acquisition so later retries do not overwrite that evidence. These fields start at zero. They are not wall-clock times.
- `freeHeapBytes` and `minFreeHeapBytes` describe memory. All Wi-Fi event counters and heap readings are for the current boot.

Run `python scripts/test_wifi_reconnect.py` for native tests. Compile both PlatformIO environments before flashing. On a test board, capture a baseline, interrupt Wi-Fi without removing power, then compare a normal power cycle. Verify stable boot count on a network interruption and an increment after reboot. No intentional undervoltage test is needed.
