# Waveshare isolated bench diagnostic

Separate PlatformIO environment. It does not modify the normal firmware, Wi-Fi credentials, presets or partition layout. No automatic panel enable, SPI traffic, image data or refresh; one explicitly requested active test per boot. Flashing replaces the running application until normal firmware is reinstalled. Do not erase flash. This is not a desktop-installable firmware package.

Reference: Waveshare 5.79-inch B/W Python driver uses reset HIGH 200 ms / LOW 1 ms / HIGH 200 ms, BUSY high means busy. Arduino example uses a different reset pulse; keep existing short pulse because Waveshare warns against long reset-low on power-gated modules. https://www.waveshare.com/wiki/5.79inch_e-Paper_Module_Manual and https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/python/lib/waveshare_epd/epd5in79.py

## Stage 1: bare XIAO

Because a USB overcurrent warning occurred, disconnect USB and all nine module wires. Check for sustained shorts with boards unpowered. Inspect connectors. If the bare XIAO has an abnormal resistance/heat or causes another warning, stop. Do not power a suspected short. Disconnect the desktop app so it releases the COM port.

Build with `pio run -e avolyn_579_isolation`. After electrical checks, explicitly upload with `pio run -e avolyn_579_isolation -t upload`. Open `pio device monitor -b 115200 --echo` and send newline-terminated `STATUS`, then `TEST_GPIO_DISCONNECTED`. GPIO5 (D4) and GPIO1 (D0) each go high for 3 seconds, then low. Meter against GND using secured probes, not adjacent bare pins. Weak BUSY bias on GPIO3 should follow pull-up/pull-down with no wire; that does not prove the connection when assembled.

## Stage 2: panel reset only

Only after Stage 1 and continuity/short checks pass, disconnect all power before reconnecting. Verify VCC/GND and PWR, RST, BUSY wire continuity. Use current-limited power suitable for the board/module and avoid powering the combined hardware from the computer after an overcurrent warning until the fault has been cleared. Do not directly jumper enable to VCC. If safe bench power/testing is unavailable, stop at Stage 1.

Booting leaves PWR low. Send `STATUS` then `TEST_RESET_CHECKED` only if the wiring and supply are confirmed safe. Firmware checks GPIO readbacks, samples BUSY during reset, tests weak BUSY bias while enabled, and turns PWR off after the bounded test. No SPI command is sent. BUSY that follows weak bias may be open/floating but can also be high impedance by design. No observed transition is not conclusive; sampling may miss short pulses. Readbacks are logic values at the ESP32, not voltage/current or signals measured at the panel. If BUSY stays high, inspect the panel's VCC, enable, reset and BUSY continuity before trying any image refresh. Send the entire serial result.

Return to the normal physical firmware using its verified package or `pio run -e avolyn_slate_579 -t upload` only after the electrical fault is resolved. No erase.
