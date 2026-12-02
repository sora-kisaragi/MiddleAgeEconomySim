"""Unit checks for the policy boundaries, price rounding and missing observations."""

import sys
from pathlib import Path
import unittest


REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts/validation"))
from compare_village_interventions import complete_duration, date_ratio, percent_point_change, validate_retail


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


if __name__ == "__main__":
    unittest.main()
