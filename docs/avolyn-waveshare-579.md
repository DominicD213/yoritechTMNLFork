# Waveshare 5.79 black/white prototype
0.2.11-dev integrates the GxEPD2 1.6.9 GDEY0579T93 driver and revised wiring that passed the standalone HELLO BUSY test. USB preset delivery and physical output were confirmed on 0.2.11-dev. The 0.2.12-dev faster-refresh prototype requires new hardware validation. Use only the new wiring with this firmware.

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

The original pin mapping failed the retest and is not supported by this version. Disconnect the display before flashing; with power off verify the new mapping before reconnecting. Never install an older physical firmware while this wiring is attached. Use 3.3 V logic. PWR goes high only during refresh and low in sleep. The first refresh shows a border and three bars or the restored preset. New USB/LAN frames are rendered by a worker after a minimum five-second cooldown following the previous completed update. The last successful refreshed ID, refreshing state, and error are separate from transfer acceptance. BUSY activity is not optical verification.

Build without flashing: pio run -e avolyn_slate_579 ; pio run -e avolyn_headless.
After a successful build and owner approval, close desktop USB serial and upload the physical target without erasing flash. Check VCC, PWR during refresh, BUSY transition, boot pattern, both halves and seam with an asymmetric frame, USB/LAN transfer, reconnect, select/delete, and saved preset restoration. Validate the initial full update, twenty partial updates, and the next full cleaning update. Check both halves and ghosting. Stop on abnormal output or power/BUSY faults.
Reference: https://www.waveshare.com/wiki/5.79inch_e-Paper_Module_Manual

## Display diagnostics (0.2.12-dev)

After a USB overcurrent warning, disconnect the display with power off and check the wiring and resistance before reconnecting. Do not jumper the enable signal to the supply or repeatedly power a suspected short. Use a current-limited bench supply for hardware troubleshooting when available.

`GET_STATUS` returns the existing device identity plus display attempt count, last stage, commanded PWR, sampled PWR/BUSY logic, refresh BUSY observation, reset reason, uptime, elapsed attempt time and fault latch. The readings are digital logic samples, not voltage/current measurements. They do not prove that VCC or the panel's internal power rails are healthy. `displayError` retains the first failure; a shutdown mismatch is also in the trace.

For the complete bounded trace, release the desktop application's USB port and open a serial terminal at 115200 baud with newline termination. Send `GET_DISPLAY_DIAGNOSTICS`. This is a read-only query; it does not enable the display or start a refresh. The last attempt is retained in RAM until reboot or another successful refresh attempt starts. No secrets or frame data are included. GxEPD2 timing chatter is disabled, but the library may emit a plain-text Busy Timeout! message on a hardware fault. The status/diagnostic JSON is still the authoritative protocol response.

On a failed initialization or refresh, the driver requests PWR LOW and latches the fault to prevent automatic repeat attempts until reboot. Check for an electrical fault before rebooting. Boot and every twenty-first subsequent changed-frame update use the existing full cleaning path. Up to twenty partial updates reconstruct both controller RAM planes using the last successful frame and new frame. Five seconds is an experimental cooldown, not a validated lifetime guarantee. One additional 26,928-byte RAM frame is retained; check heap under simultaneous USB/Wi-Fi work. PWR is disabled after every attempt. Status reports minRefreshIntervalMs, displayLastRefreshMode, displayPartialRefreshCount and displayAttemptMode. BUSY must transition on each refresh. No FORCE path exists in the integrated firmware. The firmware cannot detect USB overcurrent or measure supply voltage; do not interpret successful GPIO readback as an electrical safety clearance.

## Live widget frames (0.2.13-dev)
FRAME_BEGIN may include a liveSlot object with slot, stored frameId and stored sha256 instead of a persistent preset target. The selected slot and its stored identity must match. During staging, normal preset mutation is blocked; commit replaces only the active RAM pixels, preserving saved images and selection. FRAME_CAPS/PRESET_LIST advertise liveFrameSupported; liveFrameActive and acceptedFrameId identify the current volatile frame. Reboot restores the saved snapshot. The desktop is the live data source; no periodic LittleFS writes are needed. Existing USB and authenticated LAN transfer checks remain in force. Validate live upload, selection, deletion, reboot, stale identity rejection, and heap stability before merging.

## Low-flash prototype (0.2.14-dev)
This experimental policy keeps the existing electrical safeguards and startup full refresh, increases the automatic cleaning threshold from five to twenty changed partial frames, and skips byte-identical images even when their transfer IDs differ. Identical frames acknowledge the newest ID without energizing the panel or consuming the cleaning budget. Status exposes displayPartialRefreshLimit. Waveshare requires periodic full refresh and provides no guaranteed safe twenty-refresh count. This candidate is not a production lifetime validation; inspect ghosting, contrast and both controller halves throughout repeated cycles and discontinue the experiment if image quality degrades. Do not disable cleaning indefinitely. The pinned GxEPD2 driver still refreshes the whole panel with its partial waveform; no claim of regional refresh is made.

## On-device layout clock (0.2.15-dev)

Send a screen containing a Clock widget from desktop 0.7.1-dev.30 or newer. Keep the Slate powered to advance its clock when the computer sleeps or disconnects. USB and paired Wi-Fi use the same clock metadata. The device repaints the clock within the widget and keeps the other pixels from the last desktop frame. Calendar, weather and PC measurements update when the desktop reconnects. A full power loss clears the time reference. Send or resume live updates from the desktop to set it again. The current timezone offset and up to four upcoming offset transitions come from the computer.

Clock ticks use the existing partial-refresh interval and periodic full cleaning. Boot still performs a white clear. Each later cleaning uses the complete target image and one full waveform. Inspect the panel after several cleaning cycles to verify ghosting and contrast on the actual hardware.
