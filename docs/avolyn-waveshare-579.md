# Waveshare 5.79 black/white prototype
0.2.11-dev integrates the GxEPD2 1.6.9 GDEY0579T93 driver and revised wiring that passed the standalone HELLO BUSY test. Full application integration and optical validation are still pending. Use only the new wiring with this firmware.

| Wire | Panel | XIAO | GPIO |
|---|---|---|---|
| Brown | PWR | D1 | 2 |
| Purple | BUSY | D3 | 4 |
| White | RST | D4 | 5 |
| Green | DC | D5 | 6 |
| Orange | CS | D7 | 44 |
| Yellow | CLK | D8 | 7 |
| Blue | DIN | D10 | 9 |
| Black | GND | GND | ground |
| Red | VCC | 3V3 | 3.3 V |

The original pin mapping failed the retest and is not supported by this version. Disconnect the display before flashing; with power off verify the new mapping before reconnecting. Never install an older physical firmware while this wiring is attached. Use 3.3 V logic. PWR goes high only during refresh and low in sleep. The first refresh shows a border and three bars or the restored preset. New USB/LAN frames are rendered by a worker at a minimum 180-second interval. The last successful refreshed ID, refreshing state, and error are separate from transfer acceptance. BUSY activity is not optical verification.

Build without flashing: pio run -e avolyn_slate_579 ; pio run -e avolyn_headless.
After a successful build and owner approval, close desktop USB serial and upload the physical target without erasing flash. Check VCC, PWR during refresh, BUSY transition, boot pattern, both halves and seam with an asymmetric frame, USB/LAN transfer, reconnect, select/delete, and saved preset restoration. Allow three minutes between full refreshes.
Reference: https://www.waveshare.com/wiki/5.79inch_e-Paper_Module_Manual

## Display diagnostics (0.2.11-dev)

After a USB overcurrent warning, disconnect the display with power off and check the wiring and resistance before reconnecting. Do not jumper the enable signal to the supply or repeatedly power a suspected short. Use a current-limited bench supply for hardware troubleshooting when available.

`GET_STATUS` returns the existing device identity plus display attempt count, last stage, commanded PWR, sampled PWR/BUSY logic, refresh BUSY observation, reset reason, uptime, elapsed attempt time and fault latch. The readings are digital logic samples, not voltage/current measurements. They do not prove that VCC or the panel's internal power rails are healthy. `displayError` retains the first failure; a shutdown mismatch is also in the trace.

For the complete bounded trace, release the desktop application's USB port and open a serial terminal at 115200 baud with newline termination. Send `GET_DISPLAY_DIAGNOSTICS`. This is a read-only query; it does not enable the display or start a refresh. The last attempt is retained in RAM until reboot or another successful refresh attempt starts. No secrets or frame data are included. GxEPD2 timing chatter is disabled, but the library may emit a plain-text Busy Timeout! message on a hardware fault. The status/diagnostic JSON is still the authoritative protocol response.

On a failed initialization or refresh, the driver requests PWR LOW and latches the fault to prevent automatic repeat attempts until reboot. Check for an electrical fault before rebooting. Successful frame requests retain the normal three-minute pacing; the driver performs an initial white clear followed by the full image, as in the bench test. BUSY must transition on each refresh. No FORCE path exists in the integrated firmware. The firmware cannot detect USB overcurrent or measure supply voltage; do not interpret successful GPIO readback as an electrical safety clearance.
