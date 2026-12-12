import sys
import unittest
import subprocess
from unittest.mock import patch
from pathlib import Path

import json
import threading
import urllib.request
from urllib.error import HTTPError
from http.server import ThreadingHTTPServer

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "web"))
from engine import calculate, serialize
from server import Handler


class WebTests(unittest.TestCase):
    def test_engine_and_download(self):
        for name in ("normal", "tight", "impossible"):
            with self.subTest(name=name):
                result = calculate((ROOT / "data" / (name + ".tsv")).read_bytes())
                self.assertEqual(result["export"] is None, name == "impossible")
                self.assertEqual(len(result["rows"]), 0 if name == "impossible" else 6)
                self.assertEqual(serialize(result["records"]), result["raw"])

    def test_edits(self):
        result = calculate((ROOT / "data/normal.tsv").read_bytes())
        row = result["records"]["course"][0]
        row["名称"] = "数学实验"
        new = calculate(serialize(result["records"]))
        self.assertIn("数学实验", [lesson["课程"] for lesson in new["rows"]])
        row["教师编号"] = "99999"
        with self.assertRaisesRegex(ValueError, "不存在的教师"):
            calculate(serialize(result["records"]))

    def test_timeout_is_inconclusive(self):
        with patch("engine.subprocess.run", side_effect=subprocess.TimeoutExpired("web_solver", 8)):
            with self.assertRaisesRegex(ValueError, "尚未确定是否有解"):
                calculate((ROOT / "data/impossible.tsv").read_bytes())

    def test_browser_api(self):
        with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            base = f"http://127.0.0.1:{server.server_port}"
            with urllib.request.urlopen(base + "/api/sample/week") as response:
                sample = json.load(response)
            self.assertEqual(len(sample["rows"]), 10)
            placements = [[int(row[k]) for k in ("课程编号", "时段编号", "教室编号")]
                          for row in sample["rows"]]

            def check(rows):
                body = json.dumps({"raw": sample["raw"], "placements": rows}).encode()
                trial = urllib.request.Request(base + "/api/check", data=body,
                                               headers={"X-Timetable-Request": "1"})
                with urllib.request.urlopen(trial) as response:
                    return json.load(response)["errors"]

            self.assertEqual(check(placements), [])
            changed = [row.copy() for row in placements]
            # 教学周样例中，48 人的高数班试用同一时段已被英语课占用的 40 人教室。
            next(row for row in changed if row[0] == 1)[2] = 2
            errors = check(changed)
            self.assertTrue(any("教室冲突" in error for error in errors))
            self.assertTrue(any("容量不足" in error for error in errors))
            self.assertTrue(check(placements[:-1]))
            self.assertEqual(check(placements), [])
            request = urllib.request.Request(base + "/api/schedule", data=sample["raw"].encode(),
                                             headers={"X-Timetable-Request": "1"})
            with urllib.request.urlopen(request) as response:
                self.assertEqual(json.load(response)["export"], sample["export"])
            request.data = b"wrong data"
            with self.assertRaises(HTTPError) as failure:
                urllib.request.urlopen(request)
            self.assertEqual(failure.exception.code, 422)
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    unittest.main()
