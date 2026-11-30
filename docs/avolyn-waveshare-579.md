# Waveshare 5.79 black/white prototype
Unvalidated hardware candidate. Headless release packaging is unchanged.

| Wire | Panel | XIAO | GPIO |
|---|---|---|---|
| Brown | PWR | D4 | 5 |
| Purple | BUSY | D2 | 3 |
| White | RST | D0 | 1 |
| Green | DC | D3 | 4 |
| Orange | CS | D1 | 2 |
| Yellow | CLK | D8 | 7 |
| Blue | DIN | D10 | 9 |
| Black | GND | GND | ground |
| Red | VCC | 3V3 | 3.3 V |

GPIO3 is a strapping pin; if boot behavior changes, disconnect BUSY with power off to diagnose. Use 3.3 V logic. PWR goes high only during refresh and low in sleep. The first refresh shows a border and three bars or the restored preset. New USB/LAN frames are rendered by a worker at a minimum 180-second interval. The last successful refreshed ID, refreshing state, and error are separate from transfer acceptance. BUSY activity is not optical verification.

Build without flashing: pio run -e avolyn_slate_579 ; pio run -e avolyn_headless.
After a successful build and owner approval, close desktop USB serial and upload the physical target without erasing flash. Check VCC, PWR during refresh, BUSY transition, boot pattern, both halves and seam with an asymmetric frame, USB/LAN transfer, reconnect, select/delete, and saved preset restoration. Allow three minutes between full refreshes.
Reference: https://www.waveshare.com/wiki/5.79inch_e-Paper_Module_Manual
