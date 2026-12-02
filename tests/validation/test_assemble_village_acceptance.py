"""Exercise acceptance assembly without opening a formal simulator seed."""

import json
from pathlib import Path
import sys
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts/validation"))
from assemble_village_acceptance import AcceptanceEvidence, FAULTS, collapse
from run_village_suite import digest, verify_plan


class AcceptanceAssemblyTest(unittest.TestCase):
    def setUp(self):
        self.plan_path = REPO / "validation/village-v1/plan.json"
        self.plan, self.baseline = verify_plan(self.plan_path)
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name)

    def result(self):
        return AcceptanceEvidence(self.root, self.plan_path, self.plan, self.baseline).acceptance()

    def write(self, name, document):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(document), encoding="utf-8")

    def test_missing_evidence_keeps_every_gate_and_overall_unassessed(self):
        result = self.result()
        self.assertEqual(result["status"], "unassessed")
        self.assertEqual(tuple(result["gates"]), tuple(f"V{n:02d}" for n in range(1, 17)))
        self.assertEqual({row["status"] for row in result["gates"].values()}, {"unassessed"})

    def test_failed_frozen_primary_economy_cannot_be_replaced_by_another_seed(self):
        info = {
            "schema": "maes.village-economy.v1", "build_revision": self.plan["build_revision"],
            "plan_sha256": digest(self.plan_path), "source_config_sha256": digest(self.baseline),
            "last_committed_day": "365", "exit_reason": "finished",
        }
        self.write("economy/B0-42-365.json", {**info, "seed": "42", "run_id": "B0-42-365", "economic_status": "failed"})
        self.write("economy/B0-7-365.json", {**info, "seed": "7", "run_id": "B0-7-365", "economic_status": "passed"})
        result = self.result()
        self.assertEqual(result["gates"]["V01"]["status"], "failed")
        self.assertEqual(result["status"], "failed")
        self.assertEqual(result["evidence"]["all B0 economics"]["status"], "unassessed")

    def test_mismatched_experiment_is_not_merged_into_frozen_gate(self):
        self.write("faults/faults-index.json", {
            "schema": "maes.village-faults.v1", "code_revision": "a" * 40, "plan_sha256": digest(self.plan_path),
        })
        result = self.result()
        self.assertEqual(result["status"], "unassessed")
        self.assertIn("another format or experiment", result["evidence"]["faults"]["evidence_error"])
        self.assertEqual(collapse(["passed", "unassessed"]), "unassessed")

    def test_named_cases_cannot_stand_in_for_their_underlying_files(self):
        self.write("readiness/readiness.json", {
            "schema": "maes.village-readiness.v1", "code_revision": self.plan["build_revision"],
            "status": "foundations-verified", "build_sha256": self.plan["binary_sha256"],
            "last_committed_day": "3", "exit_reason": "finished", "junit_sha256": "0" * 64,
            "acceptance_groups": {"V11": ["nonexistent-test"]},
        })
        self.write("faults/faults-index.json", {
            "schema": "maes.village-faults.v1", "code_revision": self.plan["build_revision"],
            "plan_sha256": digest(self.plan_path), "baseline_sha256": digest(self.baseline),
            "binary_sha256": self.plan["binary_sha256"], "status": "expected_faults_detected",
            "original_sha256": {"journal.bin": "0" * 64}, "cases": dict.fromkeys(FAULTS, {}),
        })
        result = self.result()
        self.assertEqual(result["gates"]["V11"]["status"], "unassessed")
        self.assertIn("ctest.xml", result["evidence"]["readiness V11"]["evidence_error"])
        self.assertIn("original", result["evidence"]["faults"]["evidence_error"])

    def test_empty_html_cannot_prove_a_partial_report(self):
        self.write("run/manifest.json", {
            "last_committed_day": "0", "last_exported_day": "0", "simulation_status": "partial",
            "output_status": "complete", "files": [],
        })
        (self.root / "partial.html").touch()
        evidence = AcceptanceEvidence(self.root, self.plan_path, self.plan, self.baseline)
        evidence.assessments["faults"] = {"files": []}
        self.assertFalse(evidence.native_report_matches("faults", "partial.html", "run", 0, ("partial", "complete")))


if __name__ == "__main__":
    unittest.main()
