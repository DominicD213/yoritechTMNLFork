# Independent GxEPD2 hello-world test

This target uses GxEPD2 1.6.9 and its GDEY0579T93 792x272 B/W SSD1683 driver, a candidate match for Waveshare 5.79 B/W. Check panel marking if available; identical dimensions alone do not prove panel identity. Reference: https://github.com/ZinggJM/GxEPD2 and https://www.waveshare.com/wiki/5.79inch_e-Paper_Module_Manual.

**Different wiring from normal Avolyn firmware!** Disconnect the display before flashing and before rewiring. Do not use the old firmware with this wiring. Given prior USB overcurrent, check harness/board for shorts and use suitable current-limited power for the assembled hardware, not the computer's port until fault cleared. Do not force PWR high or join regulator outputs.

| Wire | Signal | XIAO | GPIO |
|---|---|---|---|
| Red | VCC | 3V3 | supply |
| Black | GND | GND | ground |
| Blue | DIN | D10 | 9 |
| Yellow | CLK | D8 | 7 |
| Orange | CS | D7 | 44 |
| Green | DC | D5 | 6 |
| White | RST | D4 | 5 |
| Purple | BUSY | D3 | 4 |
| Brown | PWR | D1 | 2 |

Build: `pio run -e avolyn_579_gxepd2_hello`. With display disconnected, after electrical checks and release of desktop USB port, upload `pio run -e avolyn_579_gxepd2_hello -t upload`. Power off before rewiring. The target has no automatic power enable, Wi-Fi, presets or desktop protocol. Open serial at 115200 baud with newline, confirm `AVOLYN_GXEPD2_HELLO_READY` (send HELP if boot message was missed), and send `HELLO` or `FORCE` once only when the wiring and power supply are verified safe. In `HELLO` mode, if BUSY remains high after the library's reset, the test aborts without sending image commands. If it goes idle, the library attempts to draw text and border. Library Busy Timeout! means failure even if the call returns. Visual change is the success criterion; no software readback confirms displayed pixels. No automatic retry. No erase or preset writes. Restore original wiring with power off before reinstalling normal Avolyn firmware.

`FORCE` is a one-shot diagnostic only. It uses the same panel driver and wiring but constructs the library with BUSY=-1, bypasses the preflight check, and uses the library's fixed delays (100 ms power-on, 2200 ms full refresh, 300 ms power-off). It samples the physical BUSY input for information only, adds a 200 ms reset-settling delay, a 2 s post-refresh margin and 500 ms after hibernate, then disables power. Do not run if the overcurrent fault or wiring/power safety is unresolved. The display must visibly change to establish success; a returned call does not prove that the panel received or executed commands. Only one attempt (either command) is permitted per boot; there is no automatic retry. Do not use this bypass in production firmware.

This target is a bench firmware, not a normal desktop update package. CI compilation does not validate hardware compatibility.

## Original-pin comparison

The separate target `avolyn_579_gxepd2_legacy_pins` uses the same driver and test commands with the original pin mapping. With the display disconnected, upload this target, then power off and reconnect using the table below. Never mix the two mappings.

| Wire | Signal | XIAO | GPIO |
|---|---|---|---|
| Red | VCC | 3V3 | supply |
| Black | GND | GND | ground |
| Blue | DIN | D10 | 9 |
| Yellow | CLK | D8 | 7 |
| Orange | CS | D1 | 2 |
| Green | DC | D3 | 4 |
| White | RST | D0 | 1 |
| Purple | BUSY | D2 | 3 |
| Brown | PWR | D4 | 5 |

GPIO3 is a strapping pin for JTAG selection (depending on eFuse configuration); test cold boots as well as a refresh. Prefer the already working revised mapping for production unless the legacy mapping is needed. The original-pin test draws **Original Pins OK**, not the previous Hello Avolyn image, to distinguish a new refresh from a retained e-paper image. Use HELLO, not FORCE, for this comparison. Repeat only after the panel's recommended refresh interval; use current-limited power and verify wiring. Normal firmware is unchanged.
