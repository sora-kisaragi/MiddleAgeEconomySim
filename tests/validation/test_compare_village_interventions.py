"""Unit checks for the policy boundaries, price rounding and missing observations."""

import csv
import io
import subprocess
import sys
from pathlib import Path
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts/validation"))
from compare_village_interventions import (
    complete_duration, date_ratio, percent_point_change, validate_retail, write_window_csv,
)


class InterventionObservationTest(unittest.TestCase):
    def test_dated_capacity_is_inclusive_and_restored(self):
        self.assertEqual([date_ratio(day, 31, 60, 13, 6) for day in (30, 31, 60, 61)], [13, 6, 6, 13])
        self.assertEqual([date_ratio(day, 31, 60, 13, 19) for day in (30, 31, 60, 61)], [13, 19, 19, 13])

    def test_minimum_price_uses_the_ceiling_of_the_product_reference(self):
        day1 = {"retail": {("1", "109"): 11, ("1", "110"): 12}}
        active = {"retail": {("1", "109"): 14, ("1", "110"): 14}}
        before = {1: day1}
        window = {"first_day": 31, "last_day": 32}
        rule = {"retail_minimum_opening_reference_ratio": [6, 5]}
        self.assertEqual(validate_retail({1: day1, 31: active, 32: active}, before, rule, window)["status"], "verified")
        result = validate_retail({1: day1, 31: active}, before, rule, window)
        self.assertEqual(result["status"], "unassessed")
        self.assertEqual(result["missing_days"], [32])
        with self.assertRaisesRegex(ValueError, "ShopActor 109 price 13, expected 14"):
            validate_retail({1: day1, 31: {"retail": {("1", "109"): 13}}}, before, rule, window)

    def test_fixed_price_uses_each_shop_quote_and_missing_quotes_stay_visible(self):
        day1 = {"retail": {("1", "109"): 11, ("1", "110"): 12}}
        window = {"first_day": 31, "last_day": 31}
        rule = {"fixed_retail_opening_quote": True}
        partial = validate_retail({1: day1, 31: {"retail": {("1", "109"): 11}}}, {1: day1}, rule, window)
        self.assertEqual(partial["status"], "unassessed")
        self.assertEqual(partial["missing_retail_quotes"][31], [{"product_id": "1", "seller": "110"}])

    def test_reported_change_is_signed_percentage_points(self):
        sound = {"fulfillment": {"numerator": "100", "denominator": "100"}}
        injured = {"fulfillment": {"numerator": "80", "denominator": "100"}}
        self.assertEqual(percent_point_change(injured, sound)["numerator"], "-20")
        self.assertIsNone(percent_point_change(None, sound))

    def test_all_committed_days_alone_do_not_complete_evidence(self):
        complete = {"evidence_status": "complete", "simulation_status": "complete", "output_status": "complete",
                    "exit_reason": "finished", "incomplete_day": None, "last_committed_day": "365",
                    "last_exported_day": "365"}
        self.assertTrue(complete_duration(complete, 365))
        self.assertFalse(complete_duration({**complete, "last_exported_day": "364"}, 365))
        self.assertFalse(complete_duration({**complete, "evidence_status": "partial"}, 365))
        self.assertFalse(complete_duration({**complete, "incomplete_day": "366"}, 365))

    def test_csv_keeps_unobserved_periods_and_observed_zero_deltas_distinct(self):
        observed = {"food_need": "200", "food_fulfilled": "96", "wheat_batch_cap": "24", "wheat_batched": "24",
                    "retail_units_sold": "0"}
        matched = {"reference": observed, "fulfillment_delta_pp": {"display": "0.000000000000"},
                   "actual_wheat_batches_delta": "0"}
        missing = {"reference": None, "fulfillment_delta_pp": None, "actual_wheat_batches_delta": None}
        result = {"condition": "PMIN", "seed": "1001", "run_id": "pmin", "reference_run_ids": {"S50": "reduction"},
                  "windows": {"intervention": {"days": [31, 60], "observed": observed,
                                               "comparisons": {"S50": matched, "B0": missing}},
                              "early_recovery": {"days": [61, 90], "observed": None,
                                                 "comparisons": {"S50": missing}}}}
        output = io.StringIO()
        write_window_csv(result, output)
        pair, absent, partial = csv.DictReader(io.StringIO(output.getvalue()))
        self.assertEqual((pair["reference_run_id"], pair["trial_retail_units_sold"], pair["actual_wheat_batches_delta"]),
                         ("reduction", "0", "0"))
        self.assertEqual((absent["reference_condition"], absent["reference_observed"], absent["fulfillment_delta_pp"]),
                         ("B0", "0", ""))
        self.assertEqual((partial["first_day"], partial["trial_observed"], partial["trial_food_need"]),
                         ("61", "0", ""))

    def test_csv_rejects_invalid_destinations_before_opening_evidence_or_outputs(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            output = folder / "result.json"
            dangling = folder / "dangling.csv"
            dangling.symlink_to(folder / "missing.csv")
            for destination in (output, output / "nested.csv", folder / "absent" / "result.csv", dangling):
                with self.subTest(destination=destination):
                    completed = subprocess.run([
                        sys.executable, "-B", REPO / "scripts/validation/compare_village_interventions.py",
                        "--plan", folder / "missing-plan.json", "--baseline", folder, "--trial", folder,
                        "--out", output, "--csv", destination,
                    ], capture_output=True, text=True)
                    self.assertEqual(completed.returncode, 1)
                    self.assertIn("new output", completed.stderr)
                    self.assertFalse(output.exists())
                    self.assertFalse((folder / "missing.csv").exists())


if __name__ == "__main__":
    unittest.main()
