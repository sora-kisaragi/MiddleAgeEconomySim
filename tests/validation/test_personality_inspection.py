"""R1: compare opening draws from the real village CLI with an independent oracle."""

import csv
from hashlib import sha256
import io
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

REPOSITORY = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("MAES_SIMULATOR", REPOSITORY / "build/MiddleAgeEconomySim")).resolve()
PROFILE = REPOSITORY / "validation/village-v1/baseline-v1.json"
SEEDS = (1, 7, 17, 42, 101, 2027, 65537, 104729, 1000003, 4294967291)
TRAITS = ("bread_preference", "cash_caution", "debt_tolerance", "job_loyalty",
          "margin_preference", "inventory_preference", "price_flexibility")
HEADER = ["seed", "actor_id", "day", "phase", "trait", "ordinal", "raw", "accepted", "trait_value"]


def oracle(seed, actor, trait):
    """Use the documented v1 wire format, independent of the C++ implementation."""
    ordinal = 0
    while True:
        fields = ("personality-v1", str(seed), str(actor), trait, str(ordinal))
        message = b"".join(len(field).to_bytes(4, "big") + field.encode("ascii") for field in fields)
        raw = int.from_bytes(sha256(message).digest()[:4], "big")
        accepted = raw < 4294959453
        yield ordinal, raw, accepted, str(raw % 10001) if accepted else ""
        if accepted:
            return
        ordinal += 1


class PersonalityInspectionTest(unittest.TestCase):
    def invoke(self, output_root, seed, extra=()):
        return subprocess.run(
            [BINARY, "--inspect-personality", "--scenario", "village-standard",
             "--village-config", PROFILE, "--seed", str(seed), *extra],
            cwd=output_root, capture_output=True, text=True, check=False, timeout=30)

    def test_real_opening_matches_all_7000_traits_and_their_draw_keys(self):
        for seed in SEEDS:
            with self.subTest(seed=seed), tempfile.TemporaryDirectory() as folder:
                actual = self.invoke(folder, seed)
                self.assertEqual(actual.returncode, 0, actual.stderr)
                self.assertEqual(actual.stderr, "")
                self.assertEqual(list(Path(folder).iterdir()), [])
                reader = csv.reader(io.StringIO(actual.stdout))
                self.assertEqual(next(reader), HEADER)
                seen = {}
                for row in reader:
                    self.assertEqual(len(row), len(HEADER))
                    key = tuple(row[:6])
                    self.assertNotIn(key, seen)
                    seen[key] = tuple(row[6:])
                expected = {
                    (str(seed), str(actor), "0", "0", trait, str(ordinal)):
                    (str(raw), str(int(accepted)), value)
                    for actor in range(1, 101) for trait in TRAITS
                    for ordinal, raw, accepted, value in oracle(seed, actor, trait)
                }
                self.assertEqual(seen, expected)

    def test_inspection_rejects_simulation_and_saved_output_options(self):
        with tempfile.TemporaryDirectory() as folder:
            for extra in (("--days", "1"), ("--run-dir", "run"), ("--timeline", "trace.csv"),
                          ("--csv", "day.csv"), ("--journal", "journal.bin"),
                          ("--recover-journal", "journal.bin"), ("--regenerate-report", "run"),
                          ("--village-condition", "B0"), ("--stop-on-impairment",)):
                with self.subTest(extra=extra):
                    result = self.invoke(folder, 42, extra)
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertIn("--inspect-personality accepts only", result.stderr)
                    self.assertEqual(result.stdout, "")
                    self.assertEqual(list(Path(folder).iterdir()), [])
