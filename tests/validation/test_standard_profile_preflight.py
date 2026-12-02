"""The standard CLI validates the frozen profile before creating any output."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


REPOSITORY = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("MAES_SIMULATOR", REPOSITORY / "build/MiddleAgeEconomySim")).resolve()
PROFILE = REPOSITORY / "validation/village-v1/baseline-candidate-g.json"


class StandardProfileTest(unittest.TestCase):
    def test_invalid_merchant_bounds_do_not_open_outputs(self):
        for low, high, at_low, at_high in (
                ("merchant_margin_min_bps", "merchant_margin_max_bps", "1400", "500"),
                ("inventory_days_min", "inventory_days_max", "3", "1"),
                ("price_change_min_bps", "price_change_max_bps", "400", "10001")):
            with self.subTest(field=low), tempfile.TemporaryDirectory() as folder:
                directory = Path(folder)
                document = json.loads(PROFILE.read_text(encoding="utf-8"))
                document["market"].update({low: at_low, high: at_high})
                config = directory / "invalid.json"
                config.write_text(json.dumps(document), encoding="utf-8")
                out = directory / "out"
                result = subprocess.run(
                    [BINARY, "--scenario", "village-standard", "--village-config", config,
                     "--seed", "1001", "--days", "1", "--run-dir", out],
                    capture_output=True, text=True, check=False)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn("invalid merchant preference range", result.stderr)
                self.assertFalse(out.exists())


if __name__ == "__main__":
    unittest.main()
