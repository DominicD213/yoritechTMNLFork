# Slate Wi-Fi stability investigation

**Scope** — Tests and investigation notes only. No new device firmware, release, or change to pairing. Keep the existing firmware installed during the baseline. The source inherited from the power diagnostics branch predates 0.2.21-dev. Do not flash a build from this test branch as an upgrade.

## Two questions to test separately

1. Does removing regular PC ping traffic repeatedly precede a station link loss? A failed Studio challenge indicates a reachability problem. A firmware link loss with reason 200 indicates a beacon timeout. A later reason 203 can describe a separate failed reassociation. An authenticated response after recovery alone cannot date the original outage.
2. Does an old rejection status shorten the next join attempt? In the existing retry helper, rejection while unassociated can end an attempt after two seconds. The rejection input is a boolean and carries no attempt ID. A host replay with the prior rejection held across a new attempt reached that cutoff. On hardware, capture the attempt start, fresh driver events, association, IP and disconnect time before attributing a delayed recovery to this path.

The 0.2.21-dev device build already requests Wi-Fi sleep off. Check actual driver power state after station start, association and recovery before changing it. The PC traffic observation remains a hypothesis. No controlled hardware trials are claimed here.

## Run host checks

From the repository root, use Python 3.10 or newer and a C++11 compiler. These checks use synthetic inputs and the checked-in retry helper. No device or network connection is required.

```sh
python -B -m unittest discover -s scripts/wifi_stability -v
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude scripts/wifi_stability/retry_timing.cpp -o /tmp/slate_retry_timing
/tmp/slate_retry_timing
```

The C++ check documents the current decision at 1,999 and 2,000 ms, the normal join and DHCP deadlines, retry guards and timer rollover. When fixing stale status, distinguish the old and fresh events in the test. A passing characterization describes today's behavior and does not validate a fix.

## Run the one-hour comparison

Use the same US English Windows PC with Python 3.10 or newer, the same paired Slate and one access point throughout. Obtain the current Slate IPv4 address from its connection settings. Keep logs on the test PC outside this repository.

1. Power the board from the wall and disconnect USB data before the trial. Let it settle. Confirm a secure Studio connection. Send a visibly changed screen once and confirm the panel refreshes. If the board cannot connect, capture a device check and diagnose that failure before attempting a comparison.
2. Keep Studio open and visible, keep the PC awake and hold the layout, live updates, power, placement and router settings constant. Stop other pings. In Test Center choose **Observe while I use Slate** and **8 hours**, leave Studio's ping unchecked and start recording. Stop early after the trial. The extra time allows for setup and a recovery sample.
3. From the repository root in PowerShell, run the following commands. The script writes to a new timestamped directory in the current working directory.

```powershell
$test = (Resolve-Path .\scripts\wifi_stability\slate_ab.py).Path
Set-Location $env:USERPROFILE
$slateIP = Read-Host "Current Slate IPv4 address"
py -3 $test record $slateIP
```

4. The script runs three pairs of phases. A uses Windows continuous ping for 15 minutes. B stops that ping for 5 minutes. Studio continues its usual checks throughout. Keep the window state and USB connection unchanged. If ping exits unexpectedly or the PC sleeps, discard the trial.
5. After all six phases, wait at least another minute for an authenticated follow-up. Stop the recorder and export the Studio test report even if the board is offline. Keep the original report and events.jsonl. In the same PowerShell window run the following command and supply the two paths when prompted.

```powershell
py -3 $test analyze
```

## Interpret the comparison

- Review warnings first. Compare assigned losses per minute across 45 minutes of A and 15 minutes of B. Check each transition. Review losses within 12 seconds of a boundary separately because detection and recording can lag. Repeated clustering near the cutoff merits a follow-up with reversed order.
- A timeout or a destination-unreachable message from the PC is not an echo reply. The ping process can end with an outstanding request and Windows can buffer output. Use the timestamps as observation times. Avoid treating the result counts as a certified packet-loss measurement.
- Compare link-loss counters, last loss time, boot count and measured IP uptime with Studio probe failures. A missing final authenticated sample can hide an outage. A USB frame acceptance cannot confirm wireless delivery. For a display check, require a wireless frame acceptance and visible changed pixels with USB disconnected.
- If only Studio fails, check LAN service health and discovery independently. If the board loses association, capture AP logs, driver power readback, channel, beacon events and retry timing. Hold router settings constant before trials on a second AP. External ping and outgoing gateway traffic are different experiments.

## Next development gates

Recover the exact 0.2.21-dev source and verify its incremental frame receiver, version, target and wiring before implementing firmware changes. Preserve a clean source archive, commit and rollback route. Keep the XIAO and future WROOM targets separate. Test fresh-event retry handling independently of any keepalive.

For a later gateway experiment use a switchable asynchronous probe to the DHCP gateway, initially every 12 seconds. Invalidate old callbacks after a lease change. Require independent evidence before escalating recovery. A router can ignore ICMP. Check paired USB and wireless transfers, saved credentials, three presets, the standalone clock, telemetry, tray operation and actual display refresh.

Compare three hours each with the internal probe off and on using the same firmware. Follow with 24 hours of normal Studio operation, 24 hours on wall power without a computer and 72 hours of endurance testing. Measure AP return and device recovery separately. Proposed targets include at least 99.9% availability, under 0.1% packet loss, mean LAN latency below 20 ms and automatic recovery within 30 seconds of AP return. Check for unexpected restarts, manual intervention and progressive memory loss. None of these targets has been verified by the host checks.

Keep raw reports, device identifiers, addresses, logs, credentials and firmware packages out of commits.
