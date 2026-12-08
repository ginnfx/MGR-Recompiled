#!/usr/bin/env python3
"""Checks for pso_cache_to_header.py: log rows and the C++ column list agree.

Run: python3 tools/shader_cache/test_pso_cache_to_header.py
"""
import io
import re
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import pso_cache_to_header as tool  # noqa: E402

RECORDER = HERE.parents[1] / "src/native/gpu/pipeline/pso_recorder.cpp"


def sample_row(fill_mode="1"):
    values = {c: "0" for c in tool.CSV_COLUMNS}
    values.update(vsHash="E27ED586C2EA1285", psHash="15CEF633FB6D5FA5",
                  declHash="621AEA991CFA4925", renderPassId="269091630",
                  fillMode=fill_mode, sampleCount="1", slopeScaledDepthBias="0",
                  vertexStrides="|".join(["0"] * 16))
    return ",".join(values[c] for c in tool.CSV_COLUMNS)


def miss_line(row):
    return ("[2026-12-04 15:56:31.594] [warning] [native] [t1] pso: render-thread "
            "compile (miss, not in residual) pass=269091630 vs=0xE27ED586C2EA1285 "
            f"ps=0x15CEF633FB6D5FA5 decl=0x621AEA991CFA4925 samples=4 rt=20 ds=33 row={row}\n")


class LogRowTests(unittest.TestCase):
    def test_columns_match_cpp_header(self):
        src = RECORDER.read_text()
        body = re.search(r"kCSVHeader =\s*((?:\"[^\"]*\"\s*)+);", src).group(1)
        cpp_columns = "".join(re.findall(r"\"([^\"]*)\"", body)).split(",")
        self.assertEqual(tool.CSV_COLUMNS, cpp_columns)

    def test_reads_row_from_miss_warning(self):
        rows = list(tool.log_rows(io.StringIO(miss_line(sample_row()))))
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["vsHash"], "E27ED586C2EA1285")
        self.assertEqual(rows[0]["renderPassId"], "269091630")

    def test_skips_old_lines_without_row(self):
        old = miss_line(sample_row()).split(" row=")[0] + "\n"
        self.assertEqual(list(tool.log_rows(io.StringIO(old))), [])

    def test_skips_row_with_wrong_column_count(self):
        bad = miss_line("E27ED586C2EA1285,15CEF633FB6D5FA5")
        self.assertEqual(list(tool.log_rows(io.StringIO(bad))), [])

    def test_emits_entry_from_log_row(self):
        row = next(tool.log_rows(io.StringIO(miss_line(sample_row()))))
        line = tool.emit_line(row)
        self.assertIn("0xE27ED586C2EA1285", line)
        self.assertNotIn(".sampleCount", line)

    def test_read_rows_drops_wireframe_from_logs(self):
        path = Path(self._tmp) / "mgr_test.log"
        path.write_text(miss_line(sample_row("2")) + miss_line(sample_row("1")))
        rows = list(tool.read_rows(path))
        self.assertEqual([r["fillMode"] for r in rows], ["1"])

    def setUp(self):
        import tempfile
        self._dir = tempfile.TemporaryDirectory()
        self._tmp = self._dir.name

    def tearDown(self):
        self._dir.cleanup()


if __name__ == "__main__":
    unittest.main()
