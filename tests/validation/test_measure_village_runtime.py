"""Check conservative decisions from bounded daily timings."""

import sys
from pathlib import Path
import tempfile
import unittest
from unittest.mock import MagicMock, patch


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/validation"))
from measure_village_runtime import RuntimeMeasurement, nearest_rank, over_limit


class MeasurementThresholdTest(unittest.TestCase):
    def test_percentile_uses_nearest_rank(self):
        self.assertEqual(nearest_rank(range(1, 21), 95), 19)
        self.assertIsNone(nearest_rank([], 95))

    def test_threshold_crossed_by_observation_interval_is_unassessed(self):
        self.assertEqual(over_limit(195, 200, 200), "passed")
        self.assertEqual(over_limit(195, 201, 200), "unassessed")
        self.assertEqual(over_limit(201, None, 200), "failed")
        self.assertEqual(over_limit(None, None, 200), "unassessed")

    def test_multiple_days_seen_at_process_exit_have_no_day_end_memory(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            for day in (1, 2):
                (folder / f"day-{day}").mkdir()
            completed = MagicMock()
            completed.poll.return_value = 0
            completed.pid = 123
            measured = RuntimeMeasurement(folder, folder, 2, False)
            with (patch("measure_village_runtime.subprocess.Popen") as process,
                  patch("measure_village_runtime.resident_tree", return_value=(8192, {100}))):
                process.return_value.__enter__.return_value = completed
                self.assertEqual(measured.spawn("fixture", ["binary"], None, None, True).returncode, 0)
            self.assertEqual([row["day"] for row in measured.day_observations], [1, 2])
            self.assertTrue(all(row["observed_tree_rss_kib"] is None for row in measured.day_observations))


if __name__ == "__main__":
    unittest.main()
