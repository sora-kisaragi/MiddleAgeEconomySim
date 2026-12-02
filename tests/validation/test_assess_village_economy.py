"""Check integer acceptance boundaries independently from the simulation."""

import sys
from pathlib import Path
import unittest


REPOSITORY = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPOSITORY / "scripts/validation"))
from assess_village_economy import depletion, finished_baseline, food_assessment, stock_assessment


LIMITS = {
    "late_population_fulfillment_bps": 9500,
    "late_minimum_individual_fulfillment_bps": 9000,
    "max_consecutive_complete_fasting": 6,
    "maximum_accumulation_opening_ratio": [1, 10],
    "maximum_accumulation_average_use_days": 7,
    "replenishment_minimum_ratio": [1, 1],
}


class EconomicBoundaryTest(unittest.TestCase):
    def food(self, village="9500", individual="9000", fasting="6"):
        return food_assessment(
            {"days": [{"day": 365, "fulfilled": village, "need": "10000"}],
             "households": {"1": {"final_30_need": "10000", "final_30_fulfilled": individual,
                                  "longest_fasting": fasting}}},
            {"windows": {"final_life": [365, 365]}, "thresholds": LIMITS})

    def test_population_and_individual_use_exact_thresholds(self):
        self.assertTrue(self.food()["passed"])
        self.assertFalse(self.food(village="9499")["population_passed"])
        self.assertEqual(self.food(individual="8999")["failed_households"], ["1"])
        self.assertEqual(self.food(fasting="7")["failed_households"], ["1"])

    def test_remaining_stock_requires_replenishment_and_a_bounded_increase(self):
        self.assertTrue(stock_assessment(100, 110, 100, 90, LIMITS, 90)["passed"])
        self.assertFalse(stock_assessment(100, 111, 101, 90, LIMITS, 90)["passed"])
        self.assertFalse(stock_assessment(100, 99, 100, 90, LIMITS, 90)["passed"])
        self.assertFalse(stock_assessment(100, 100, 89, 90, LIMITS, 90)["passed"])
        self.assertEqual(stock_assessment(0, 9, 112, 103, LIMITS, 90)["accumulation_limit"], "9")
        self.assertTrue(stock_assessment(0, 9, 112, 103, LIMITS, 90)["passed"])

    def test_cash_depletion_limit_uses_integer_cross_multiplication(self):
        self.assertTrue(depletion(100, 90, 1000))
        self.assertFalse(depletion(100, 89, 1000))
        self.assertTrue(depletion(0, 0, 1000))
        self.assertFalse(depletion(0, -1, 1000))

    def test_normal_completion_requires_both_declared_statuses_and_all_days(self):
        plan = {"formal_days": 365}
        correct = {"simulation_status": "complete", "output_status": "complete", "evidence_status": "complete",
                   "exit_reason": "finished", "incomplete_day": None, "last_committed_day": "365",
                   "last_exported_day": "365"}
        self.assertTrue(finished_baseline(correct, plan))
        for invalid in ({"output_status": "failed"}, {"simulation_status": "unknown"},
                        {"incomplete_day": "365"}, {"last_exported_day": "364"}, {"exit_reason": "manual stop"}):
            with self.subTest(invalid=invalid):
                self.assertFalse(finished_baseline({**correct, **invalid}, plan))


if __name__ == "__main__":
    unittest.main()
