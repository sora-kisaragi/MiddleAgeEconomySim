"""Check that only declared external fields can be ignored by comparisons."""

import sys
from pathlib import Path
import struct
import unittest
from unittest.mock import patch


REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts/validation"))
from compare_village_replays import Difference, assert_equal, journal_comparison, stable_json
from village_journal import Frame, Kind


class CanonicalComparisonTest(unittest.TestCase):
    def test_key_order_is_external_but_numeric_type_is_preserved(self):
        self.assertEqual(stable_json({"y": None, "x": "12"}), stable_json({"x": "12", "y": None}))
        for changed in (12, False, None):
            with self.subTest(changed=changed):
                with self.assertRaisesRegex(Difference, r"\$\.x"):
                    assert_equal({"x": "12"}, {"x": changed}, "opening")

    def test_first_changed_ordered_event_field_is_reported(self):
        earlier = [{"choice": "first"}, {"choice": "second"}]
        with self.assertRaisesRegex(Difference, r"\$\[0\]\.choice"):
            assert_equal(earlier, list(reversed(earlier)), "decision trace")

    def test_equal_journals_still_need_every_expected_day(self):
        records = (Frame(1, Kind.OPENING, b""), Frame(2, Kind.START, struct.pack("<QQ", 1, 0)),
                   Frame(3, Kind.COMMIT, struct.pack("<Q", 1)))
        with (patch("compare_village_replays.frames", side_effect=lambda _path: iter(records)),
              patch("compare_village_replays.opening", return_value={"extensions": {}})):
            with self.assertRaisesRegex(ValueError, r"closed 1 days, expected 2"):
                journal_comparison(Path("a"), Path("b"), "a", "b", 2)


if __name__ == "__main__":
    unittest.main()
