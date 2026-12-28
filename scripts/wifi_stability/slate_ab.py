"""External ping comparison for Slate. Python 3.10+, Windows. No firmware or Studio writes."""

import argparse
import datetime as dt
import ipaddress
import itertools
import json
import os
import re
import subprocess
import threading
import time
from pathlib import Path

SCHEDULE = [
    (f"{letter}{i}", seconds)
    for i in (1, 2, 3)
    for letter, seconds in [("A", 900), ("B", 300)]
]


def local_ip(ip):
    address = ipaddress.IPv4Address(ip)
    if not any(
        address in ipaddress.ip_network(n)
        for n in ("10.0.0.0/8", "192.168.0.0/16", "172.16.0.0/12")
    ):
        raise ValueError("Use only the private IPv4 address of your Slate.")
    return str(address)


def parse(line, ip):
    # US English Windows ping. Never count an ICMP unreachable from the PC as success.
    s = line.strip().lower()
    if "unreachable" in s:
        return {"result": "unreachable"}
    if "timed out" in s:
        return {"result": "timeout"}
    if "general failure" in s or "transmit failed" in s:
        return {"result": "local_error"}
    if not s:
        return None
    if s.startswith("pinging "):
        return None
    match = re.search(r"time([=<])([0-9]+)ms\s+ttl=", s)
    if match and s.startswith("reply from " + ip + ":"):
        return {"result": "reply", "ms": int(match[2]), "upperBound": match[1] == "<"}
    return {"result": "unparsed"}


def record(ip, folder):
    ip = local_ip(ip)
    if os.name != "nt":
        raise SystemExit("Use a Windows PC for the ping run.")
    ping = Path(os.environ["SystemRoot"]) / "System32" / "PING.EXE"
    if not ping.is_file():
        raise SystemExit("Windows ping.exe was not found.")
    folder.mkdir(exist_ok=False)
    print("Recording to", folder.resolve(), flush=True)
    start = time.monotonic()
    lock = threading.Lock()
    with (folder / "events.jsonl").open("x", encoding="utf8") as f:

        def log(kind, phase, **fields):
            with lock:
                f.write(
                    json.dumps(
                        dict(
                            event=kind,
                            phase=phase,
                            utcMs=time.time_ns() // 1000000,
                            elapsedMs=round((time.monotonic() - start) * 1000),
                            **fields,
                        )
                    )
                    + "\n"
                )
                f.flush()

        def receive(stream, phase):
            for line in stream:
                item = parse(line, ip)
                if item:
                    log("ping", phase, **item)

        for phase, seconds in SCHEDULE:
            print(
                phase,
                seconds // 60,
                "min",
                "ping ON" if phase.startswith("A") else "ping OFF",
                flush=True,
            )
            proc = None
            try:
                log("start", phase)
                if phase.startswith("A"):
                    proc = subprocess.Popen(
                        [str(ping), "-t", ip],
                        stdout=subprocess.PIPE,
                        stderr=subprocess.STDOUT,
                        text=True,
                        encoding="ascii",
                        errors="replace",
                    )
                    reader = threading.Thread(
                        target=receive, args=(proc.stdout, phase), daemon=True
                    )
                    reader.start()
                deadline = time.monotonic() + seconds
                while True:
                    left = deadline - time.monotonic()
                    if left <= 0:
                        break
                    if proc is not None and proc.poll() is not None:
                        raise RuntimeError("Ping exited early. Discard this trial.")
                    time.sleep(min(left, 0.5))
            finally:
                if proc is not None:
                    if proc.poll() is None:
                        proc.terminate()
                    proc.wait(timeout=5)
                    reader.join(timeout=5)
                    if reader.is_alive():
                        raise RuntimeError("Could not drain ping output.")
                    proc.stdout.close()
            log("end", phase)
        log("complete", "done")
    print("Done. Export the Studio test report and keep events.jsonl.")


def analyze(lines, data):
    run = data["run"]
    rows = [json.loads(x) for x in lines if x.strip()]
    expected = [(event, name) for name, _ in SCHEDULE for event in ("start", "end")] + [
        ("complete", "done")
    ]
    markers = [(r["event"], r["phase"]) for r in rows if r["event"] != "ping"]
    if markers != expected or rows[-1]["event"] != "complete":
        raise ValueError("Incomplete run. Keep the log for diagnosis.")
    start = round(
        dt.datetime.fromisoformat(run["started"].replace("Z", "+00:00")).timestamp()
        * 1000
    )
    warnings = []
    events = run["events"]
    if run["plan"] != "observe" or run["ping"] or run["trimmed"]:
        warnings.append(
            "Recorder plan, ping setting or trimming invalidates comparison."
        )
    if any(
        e["type"]
        in (
            "hidden",
            "visible",
            "usb-closed",
            "usb-open",
            "monitor-interrupted",
            "boot-changed",
            "uptime-decreased",
            "pairing-changed",
        )
        for e in events
    ):
        warnings.append("Studio, USB, boot or monitoring changed.")
    if run.get("uncertainLosses"):
        warnings.append("Some losses could not be assigned.")
    if run.get("usbAtStart") or any(
        e["type"] == "frame-accepted" and e.get("usb") for e in events
    ):
        warnings.append("USB present. Cannot establish wireless-only delivery.")
    if (
        not events
        or start > rows[0]["utcMs"]
        or start + events[-1]["ms"] < rows[-1]["utcMs"] - 1000
    ):
        warnings.append("Studio recording does not cover all six phases.")
    if any(abs(r["utcMs"] - rows[0]["utcMs"] - r["elapsedMs"]) > 1000 for r in rows):
        warnings.append("PC clock shift. Timing may be invalid.")
    if any(b["elapsedMs"] < a["elapsedMs"] for a, b in itertools.pairwise(rows)):
        raise ValueError("The phase log is out of order.")
    report = {}
    bounds = []
    for name, duration in SCHEDULE:
        group = [r for r in rows if r["phase"] == name]
        lo, hi = group[0]["utcMs"], group[-1]["utcMs"]
        if group[-1]["event"] != "end" or abs((hi - lo) - duration * 1000) > 2000:
            warnings.append(name + " timing invalid.")
        if bounds and abs(lo - bounds[-1][1]) > 2000:
            warnings.append(name + " unexpected gap between phases.")
        bounds.append((lo, hi))
        echoed = [r for r in group if r["event"] == "ping"]
        times = [r["ms"] for r in echoed if r["result"] == "reply"]
        if name.startswith("A") and (
            len(echoed) < duration / 5 or any(r["result"] == "unparsed" for r in echoed)
        ):
            warnings.append(name + " missing or unparsed ping output.")
        if name.startswith("B") and echoed:
            warnings.append(name + " unexpected ping output.")
        segment = [e for e in events if lo <= start + e["ms"] < hi]
        stats = {
            k: sum(e["type"] == k for e in segment)
            for k in (
                "authenticated",
                "probe-failed",
                "desktop-offline",
                "desktop-recovered",
            )
        }
        stats["duration_seconds"] = (hi - lo) / 1000
        stats["frame_acceptances_by_transport"] = {
            k: sum(e["type"] == "frame-accepted" and e.get("usb") is b for e in segment)
            for k, b in [("usb", True), ("wifi", False)]
        }
        stats["ping_results"] = {
            k: sum(r["result"] == k for r in echoed)
            for k in ("reply", "unreachable", "timeout", "local_error", "unparsed")
        }
        stats["mean_reply_ms_upper_bound"] = (
            round(sum(times) / len(times), 3) if times else None
        )
        stats["recorded_link_losses"] = []
        report[name] = stats
    uncertain = []
    for e in events:
        if e["type"] != "link-loss":
            continue
        t = e.get("estimatedMs")
        # Reserve more than one full 5 s network stage either side of each transition.
        i = next(
            (
                i
                for i, (a, b) in enumerate(bounds)
                if t is not None and a + 12000 < start + t < b - 12000
            ),
            None,
        )
        if i is None or e.get("assignedTo") == "uncertain":
            uncertain.append({"estimatedMs": t, "reason": e.get("reason")})
        else:
            report[SCHEDULE[i][0]]["recorded_link_losses"].append(
                {
                    "reason": e.get("reason"),
                    "secondsIntoPhase": (start + t - bounds[i][0]) / 1000,
                }
            )
    intervals = {}
    for letter in ("A", "B"):
        phases = [s for label, s in report.items() if label.startswith(letter)]
        seconds = sum(s["duration_seconds"] for s in phases)
        total = sum(len(s["recorded_link_losses"]) for s in phases)
        intervals[letter] = {
            "duration_seconds": seconds,
            "assigned_link_losses": total,
            "assigned_losses_per_minute": round(total * 60 / seconds, 4)
            if seconds > 0
            else None,
        }
    if not any(
        e["type"] == "authenticated" and start + e["ms"] >= bounds[-1][1]
        for e in events
    ):
        warnings.append(
            "No successful follow-up sample. Final outages may be unobserved."
        )
    return {
        "warnings": warnings,
        "intervals": intervals,
        "phases": report,
        "boundaryOrUnassigned": uncertain,
        "caveat": "Counts are observations. A missing final ping, a silent device or a delayed loss report can censor the data. No automatic pass or causal claim.",
    }


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="action", required=True)
    rec = sub.add_parser("record")
    rec.add_argument("ip")
    a = sub.add_parser("analyze")
    a.add_argument("events", type=Path, nargs="?")
    a.add_argument("report", type=Path, nargs="?")
    args = p.parse_args()
    if args.action == "record":
        record(args.ip, Path("Slate-AB-" + time.strftime("%Y%m%d-%H%M%S")))
    else:
        if not args.events:
            args.events = Path(
                input("Drag events.jsonl here and press Enter > ").strip().strip('"')
            )
        if not args.report:
            args.report = Path(
                input("Drag Studio JSON here and press Enter > ").strip().strip('"')
            )
        result = analyze(
            args.events.read_text(encoding="utf8").splitlines(),
            json.loads(args.report.read_text(encoding="utf-8-sig")),
        )
        output = args.events.with_name(
            "comparison-" + time.strftime("%Y%m%d-%H%M%S") + ".json"
        )
        with output.open("x", encoding="utf8") as f:
            json.dump(result, f, indent=2)
        print(json.dumps(result, indent=2))
