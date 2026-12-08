"""Verify planning and input prerequisites without opening the formal seeds."""

import json
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts/validation"))
from run_village_suite import CONDITIONS, SEEDS, Run, matrix, run_suite, verify_plan

BINARY = Path(os.environ.get("MAES_SIMULATOR", REPO / "build/MiddleAgeEconomySim")).resolve()


class VillageSuiteTest(unittest.TestCase):
    def test_expected_unique_runs(self):
        items = matrix("acceptance")
        self.assertEqual(len(items), 80)
        self.assertEqual({run.identifier for run in items}, {f"{c}-{s}-365" for c in CONDITIONS for s in SEEDS})
        self.assertEqual([(run.condition, run.seed, run.days) for run in matrix("smoke")],
                         [(case, "42", 30) for case in ("B0", "S50", "D150")])

    def test_existing_output_is_not_changed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            sentinel = root / "existing.txt"
            sentinel.write_text("original", encoding="utf-8")
            result = subprocess.run([
                sys.executable, REPO / "scripts/validation/run_village_suite.py",
                "--suite", "smoke", "--plan", REPO / "validation/village-v1/plan-draft.json",
                "--binary", BINARY, "--out", root], capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertEqual(sentinel.read_text(encoding="utf-8"), "original")
            self.assertEqual(sorted(root.iterdir()), [sentinel])

    def test_plan_parameters_match_the_implementation_before_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            baseline = root / "baseline-v1.json"
            baseline.write_text("{}\n", encoding="utf-8")
            plan_path = root / "plan.json"
            draft = REPO / "validation/village-v1/plan-draft.json"
            plan = json.loads(draft.read_text(encoding="utf-8"))
            plan["status"] = "frozen"
            plan["build_revision"] = "a" * 40
            plan["binary_sha256"] = hashlib.sha256(BINARY.read_bytes()).hexdigest()
            plan["files_sha256"] = {baseline.name: hashlib.sha256(baseline.read_bytes()).hexdigest()}
            plan_path.write_text(json.dumps(plan), encoding="utf-8")
            self.assertEqual(verify_plan(plan_path)[1], baseline)
            for condition, field, invalid in (
                    ("S50", "wheat_capacity_ratio", [999, 0]),
                    ("D150", "household_food_need", 4),
                    ("PFIX", "fixed_retail_opening_quote", 1)):
                with self.subTest(condition=condition):
                    changed = json.loads(json.dumps(plan))
                    row = next(row for row in changed["conditions"] if row["id"] == condition)
                    row[field] = invalid
                    plan_path.write_text(json.dumps(changed), encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, "intervention parameters"):
                        verify_plan(plan_path)
                    out = root / "run"
                    result = subprocess.run([
                        sys.executable, REPO / "scripts/validation/run_village_suite.py",
                        "--suite", "smoke", "--plan", plan_path, "--binary", BINARY, "--out", out],
                        capture_output=True, text=True, check=False)
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertIn("intervention parameters", result.stderr)
                    self.assertFalse(out.exists())
            out = root / "missing-metadata"
            del plan["build_revision"]
            plan_path.write_text(json.dumps(plan), encoding="utf-8")
            result = subprocess.run([
                sys.executable, REPO / "scripts/validation/run_village_suite.py",
                "--suite", "smoke", "--plan", plan_path, "--binary", BINARY, "--out", out],
                capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn("build revision or binary hash is missing", result.stderr)
            self.assertFalse(out.exists())
            plan["build_revision"] = "a" * 40
            plan_path.write_text(json.dumps(plan), encoding="utf-8")
            result = subprocess.run([
                sys.executable, REPO / "scripts/validation/run_village_suite.py",
                "--suite", "smoke", "--plan", plan_path, "--binary", BINARY, "--out", out],
                capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn("revision does not match", result.stderr)
            self.assertFalse(out.exists())

    def test_excessive_intervention_floor_rejects_before_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = REPO / "validation/village-v1/baseline-candidate-e.json"
            data = json.loads(source.read_text(encoding="utf-8"))
            data["market"]["maximum_retail_price"] = "12"
            configuration = root / "invalid-price-ceiling.json"
            configuration.write_text(json.dumps(data), encoding="utf-8")
            destination = root / "run"
            result = subprocess.run([BINARY, "--scenario", "village-standard", "--village-config", configuration,
                                     "--village-condition", "PMIN", "--seed", "1001", "--days", "1",
                                     "--run-dir", destination], capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn("exceeds the registered price ceiling", result.stderr)
            self.assertFalse(destination.exists())

    def test_actual_calibration_run_has_manifest_and_offline_report(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            configuration = REPO / "validation/village-v1/baseline-candidate-e.json"
            original = root / "build-probe"
            subprocess.run([BINARY, "--scenario", "village-standard", "--village-config", configuration,
                            "--village-condition", "B0", "--seed", "1001", "--days", "1", "--run-dir", original],
                           capture_output=True, check=True)
            revision = json.loads((original / "config.json").read_text(encoding="utf-8"))["code_revision"]
            run_id = Run("SD", "1001", 2)
            args = SimpleNamespace(binary=BINARY, plan=REPO / "validation/village-v1/plan-draft.json",
                                   suite="calibration-test", out=root / "suite")
            self.assertEqual(run_suite(args, {"build_revision": revision}, configuration, [run_id]), 0)
            index = json.loads((args.out / "run-index.json").read_text(encoding="utf-8"))
            result = index["runs"][0]
            self.assertEqual(result["state"], "complete")
            self.assertEqual(result["last_committed_day"], 2)
            self.assertEqual(result["last_exported_day"], 2)
            self.assertEqual(result["acceptance"], "unassessed")
            self.assertEqual(len(result["report_sha256"]), 64)
            self.assertTrue((args.out / run_id.identifier / "report.html").is_file())

    def test_merchant_audit_distinguishes_design_from_a_more_permissive_configuration(self):
        candidates = (
            ("calibration-v2/baseline-candidate-s.json", 0),
            ("calibration-v2/baseline-candidate-q.json", 3),
        )
        with tempfile.TemporaryDirectory() as directory:
            for name, expected_status in candidates:
                with self.subTest(config=name):
                    output = Path(directory) / f"run-{expected_status}"
                    report = output.with_suffix(".json")
                    configuration = REPO / "validation/village-v1" / name
                    subprocess.run([BINARY, "--scenario", "village-standard", "--village-config", configuration,
                                    "--village-condition", "B0", "--seed", "1002", "--days", "1",
                                    "--run-dir", output], capture_output=True, check=True)
                    args = [sys.executable, "-B", REPO / "scripts/validation/check_village_merchant_capacity.py",
                            "--run", output, "--out", report]
                    checked = subprocess.run(args, capture_output=True, text=True, check=False)
                    self.assertEqual(checked.returncode, expected_status, checked.stderr)
                    result = json.loads(report.read_text(encoding="utf-8"))
                    self.assertEqual(result["passed"], expected_status == 0)
                    self.assertEqual(result["merchant_days"], 2)
                    if expected_status == 3:
                        self.assertEqual(result["design_violation_merchant_days"], 2)
                        self.assertEqual(result["examples"][0]["units"], 100)
                        self.assertEqual(result["examples"][0]["design_limit"], 52)
                    else:
                        report.unlink()
                        config = output / "config.json"
                        original = config.read_bytes()
                        identity = json.loads(original)
                        identity["seed"] = "42"
                        config.write_text(json.dumps(identity), encoding="utf-8")
                        rejected = subprocess.run(args, capture_output=True, text=True, check=False)
                        self.assertEqual(rejected.returncode, 2, rejected.stderr)
                        self.assertIn("configuration does not match", rejected.stderr)
                        self.assertFalse(report.exists())
                        config.write_bytes(original)
                        with (output / "journal.bin").open("ab") as journal:
                            journal.write(b"extra unregistered data")
                        rejected = subprocess.run(args, capture_output=True, text=True, check=False)
                        self.assertEqual(rejected.returncode, 2, rejected.stderr)
                        self.assertIn("journal does not match", rejected.stderr)
                        self.assertFalse(report.exists())


if __name__ == "__main__":
    unittest.main()
