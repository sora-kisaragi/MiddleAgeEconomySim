"""Check the v4 formal boundary without generating a formal observation."""

import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "scripts/validation"
sys.path.insert(0, str(SCRIPTS))
from run_village_baseline_v4_seed import registered_control, require_control  # noqa: E402
from collect_village_baseline_revision import verify_v4_capacity  # noqa: E402

PLAN = ROOT / "validation/village-v4/plan.json"


class VillageBaselineV4Test(unittest.TestCase):
    def run_rejected(self, directory, reason, arguments):
        out = directory / "never-created"
        result = subprocess.run([sys.executable, "-B", SCRIPTS / "run_village_baseline_v4_seed.py",
                                 "--runner", SCRIPTS / "run_village_suite.py",
                                 "--binary", directory / "not-a-binary", "--out", out, *arguments],
                                capture_output=True, text=True, check=False)
        self.assertEqual(2, result.returncode, result.stderr)
        self.assertIn(reason, result.stderr)
        self.assertFalse(out.exists())

    def test_formal_shard_refuses_unapproved_plan_before_touching_the_binary(self):
        with TemporaryDirectory() as tmp:
            workspace = Path(tmp)
            self.run_rejected(workspace, "require the approved plan hash", ["--seed", "42"])
            self.run_rejected(workspace, "require the approved plan hash",
                              ["--seed", "42", "--approved-plan-sha256", "0" * 64,
                               "--control-receipt", workspace / "bogus.json"])

    def test_v4_control_cannot_be_substituted_by_changing_acceptance(self):
        plan = json.loads(PLAN.read_text())
        receipt = registered_control(PLAN, plan)
        self.assertEqual("1002", receipt["seed"])
        self.assertNotIn(receipt["seed"], plan["formal_seeds"])
        self.assertEqual(365, receipt["days"])
        self.assertEqual("42", plan["baseline_success_seed"])
        plan["windows"]["final_circulation"] = [275, 364]
        with self.assertRaisesRegex(ValueError, "changed the frozen v3 acceptance"):
            registered_control(PLAN, plan)

    def test_saved_capacity_round_trips_actor_ids_and_rejects_a_changed_coefficient(self):
        with TemporaryDirectory() as tmp:
            receipt = Path(tmp) / "capacity.json"
            replayed = {"configured_units_per_slot": {9: 4, 110: 4}, "passed": True}
            receipt.write_text(json.dumps(replayed))
            verify_v4_capacity(receipt, replayed)
            receipt.write_text(json.dumps({"configured_units_per_slot": {9: 8, 110: 4}, "passed": True}))
            with self.assertRaisesRegex(ValueError, "differs from independent replay"):
                verify_v4_capacity(receipt, replayed)

    def test_control_receipt_rejects_a_different_plan_or_noncanonical_day_count(self):
        plan = json.loads(PLAN.read_text())
        expected = registered_control(PLAN, plan)
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "control-receipt.json"
            path.write_text(json.dumps(expected))
            require_control(path, expected)
            for change in ({"plan_sha256": "0" * 64}, {"days": 365.0}):
                with self.subTest(change=change):
                    path.write_text(json.dumps({**expected, **change}))
                    with self.assertRaisesRegex(ValueError, "does not match the registered v4 replay"):
                        require_control(path, expected)
