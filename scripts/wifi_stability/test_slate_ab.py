import json
import unittest
from datetime import datetime, timezone

import slate_ab as ab

IP = "192.168.87.23"


class TestAB(unittest.TestCase):
    def test_windows(self):
        self.assertEqual(
            ab.parse("Reply from 192.168.87.12: Destination host unreachable.", IP)[
                "result"
            ],
            "unreachable",
        )
        self.assertEqual(
            ab.parse("Reply from 192.168.87.23: bytes=32 time=1725ms TTL=255", IP)[
                "ms"
            ],
            1725,
        )
        self.assertEqual(
            ab.parse("Reply from 192.168.87.23: bytes=32 time<1ms TTL=255", IP)[
                "upperBound"
            ],
            True,
        )
        self.assertEqual(
            ab.parse("Reply from 192.168.87.230: bytes=32 time=2ms TTL=255", IP)[
                "result"
            ],
            "unparsed",
        )
        self.assertEqual(ab.parse("Request timed out.", IP)["result"], "timeout")
        self.assertIsNone(ab.parse("Pinging 192.168.87.23 with 32 bytes of data:", IP))

    def test_address(self):
        self.assertEqual(ab.local_ip(IP), IP)
        for bad in [
            "203.0.113.12",
            "localhost",
            "-t",
            "::1",
            "127.0.0.1",
            "192.168.87.23;del",
        ]:
            with self.assertRaises(ValueError):
                ab.local_ip(bad)

    def setUp(self):
        self.rows = []
        t = 0

        def log(event, phase, **kw):
            self.rows.append(
                json.dumps(
                    dict(event=event, phase=phase, elapsedMs=t, utcMs=t + 10000, **kw)
                )
            )

        for name, duration in ab.SCHEDULE:
            log("start", name)
            for i in range(duration):
                if name.startswith("A"):
                    log("ping", name, result="reply", ms=6)
                t += 1000
            log("end", name)
        log("complete", "done")
        self.data = {
            "run": {
                "plan": "observe",
                "ping": False,
                "trimmed": 0,
                "started": datetime.fromtimestamp(0, timezone.utc).isoformat(),
                "events": [
                    {"type": "phase", "ms": 0},
                    {"type": "frame-accepted", "usb": False, "ms": 35000},
                    {"type": "probe-failed", "ms": 940000},
                    {
                        "type": "link-loss",
                        "estimatedMs": 910001,
                        "ms": 950000,
                        "reason": 200,
                    },
                    {
                        "type": "link-loss",
                        "estimatedMs": 971000,
                        "ms": 1310000,
                        "reason": 200,
                    },
                    {"type": "authenticated", "ms": t + 15000},
                ],
            }
        }

    def test_boundaries(self):
        s = ab.analyze(self.rows, self.data)
        self.assertEqual(len(s["boundaryOrUnassigned"]), 1)
        self.assertEqual(s["warnings"], [])
        self.assertEqual(s["phases"]["A1"]["frame_acceptances_by_transport"]["wifi"], 1)
        self.assertEqual(
            s["phases"]["B1"]["recorded_link_losses"][0]["secondsIntoPhase"], 61
        )
        self.assertEqual(s["phases"]["B1"]["probe-failed"], 1)
        for n in ("1", "2", "3"):
            self.assertEqual(s["phases"]["A" + n]["ping_results"]["reply"], 900)
            self.assertEqual(s["phases"]["B" + n]["ping_results"]["reply"], 0)

    def test_normalization(self):
        s = ab.analyze(self.rows, self.data)
        self.assertEqual(s["intervals"]["A"]["duration_seconds"], 2700)
        self.assertEqual(s["intervals"]["B"]["duration_seconds"], 900)
        self.assertEqual(s["intervals"]["B"]["assigned_losses_per_minute"], 0.0667)

    def test_missing_phase_end(self):
        with self.assertRaises(ValueError):
            ab.analyze(
                [
                    row
                    for row in self.rows
                    if not (
                        json.loads(row)["phase"] == "B2"
                        and json.loads(row)["event"] == "end"
                    )
                ],
                self.data,
            )

    def test_usb_fallback(self):
        self.data["run"]["events"][1]["usb"] = True
        s = ab.analyze(self.rows, self.data)
        self.assertEqual(s["phases"]["A1"]["frame_acceptances_by_transport"]["usb"], 1)
        self.assertEqual(s["phases"]["A1"]["frame_acceptances_by_transport"]["wifi"], 0)
        self.assertTrue(any("USB present" in w for w in s["warnings"]))

    def test_no_raw_export(self):
        self.data["run"]["events"][3]["other"] = "private-test-value"
        self.assertNotIn(
            "private-test-value", json.dumps(ab.analyze(self.rows, self.data))
        )

    def test_censored(self):
        with self.assertRaises(ValueError):
            ab.analyze(self.rows[:-1], self.data)
        self.data["run"].update(ping=True, usbAtStart=True)
        self.data["run"]["events"].pop()
        self.assertGreaterEqual(len(ab.analyze(self.rows, self.data)["warnings"]), 4)


if __name__ == "__main__":
    unittest.main()
