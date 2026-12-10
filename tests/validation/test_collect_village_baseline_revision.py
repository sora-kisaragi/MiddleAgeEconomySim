import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile


REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts/validation"))

from collect_village_baseline_revision import collect, regular_tar_member, summarize_status  # noqa: E402
import run_village_suite as runner  # noqa: E402


class BaselineRevisionCollectionTest(unittest.TestCase):
    def test_mandatory_pass_does_not_replace_all_audits_and_economic_assessments(self):
        rows = [{"seed": run.seed, "technical_status": "passed",
                 "merchant_capacity_status": "passed",
                 "economic_status": "passed" if run.seed == "42" else "failed"}
                for run in runner.matrix("baseline")]
        self.assertEqual(summarize_status(rows, "42", True, True)["issue_78_gate"], "passed")
        self.assertEqual(summarize_status(rows, "42", False, True)["issue_78_gate"], "failed")
        self.assertEqual(summarize_status(rows, "42", True, False)["issue_78_gate"], "failed")
        rows[0]["merchant_capacity_status"] = "failed"
        self.assertEqual(summarize_status(rows, "42", True, True)["issue_78_gate"], "failed")
        rows[0]["merchant_capacity_status"] = "unassessed"
        self.assertEqual(summarize_status(rows, "42", True, True)["issue_78_gate"], "unassessed")
        rows[0]["merchant_capacity_status"] = "passed"
        rows[0]["economic_status"] = "unassessed"
        self.assertEqual(summarize_status(rows, "42", True, True)["issue_78_gate"], "unassessed")
        rows[0]["economic_status"] = "failed"
        rows[0]["technical_status"] = "invalid"
        self.assertEqual(summarize_status(rows, "42", True, True)["issue_78_gate"], "unassessed")
        next(row for row in rows if row["seed"] == "42")["economic_status"] = "failed"
        self.assertEqual(summarize_status(rows, "42", True, True)["issue_78_gate"], "failed")

    @unittest.skipUnless(shutil.which("zstd"), "the Actions artifact format requires zstd")
    def test_collection_reads_a_partial_shard_and_rejects_a_damaged_shard_independently(self):
        plan_path = REPO / "validation/village-v2/plan.json"
        plan = json.loads(plan_path.read_text())
        with TemporaryDirectory() as temporary:
            temp = Path(temporary)
            payload = temp / "issue-78/baseline/B0-42-365/B0-42-365"
            day = payload / "day-1"
            day.mkdir(parents=True)
            for name in ("day.json", "actors.csv", "sectors.csv", "inventory.csv"):
                (day / name).touch()
            index = {
                "schema": "maes.village-run-index.v1", "suite": "baseline",
                "plan_sha256": hashlib.sha256(plan_path.read_bytes()).hexdigest(),
                "binary_sha256": plan["binary_sha256"], "code_revision": plan["build_revision"],
                "baseline_sha256": plan["files_sha256"][plan["baseline"]],
                "runs": [{"id": "B0-42-365", "seed": "42", "condition": "B0", "days": 365,
                          "state": "running"}],
            }
            (payload.parents[1] / "run-index.json").write_text(json.dumps(index))
            tar = temp / "shard.tar"
            with tarfile.open(tar, "w") as archive:
                archive.add(temp / "issue-78", arcname="issue-78")
            blob = subprocess.check_output(["zstd", "-q", "-c", "--", tar])
            with ZipFile(temp / "issue-78-v2-B0-42.zip", "w") as archive:
                archive.writestr("B0-42.tar.zst", blob)
                archive.writestr("B0-42.sha256", hashlib.sha256(blob).hexdigest() + "  B0-42.tar.zst\n")
            with ZipFile(temp / "issue-78-v2-B0-7.zip", "w") as archive:
                archive.writestr("B0-7.tar.zst", blob)
                archive.writestr("B0-7.sha256", ("0" * 64) + "  B0-7.tar.zst\n")
            (payload.parents[1] / "run-index.json").write_text("[]")
            with tarfile.open(tar, "w") as archive:
                archive.add(temp / "issue-78", arcname="issue-78")
            blob = subprocess.check_output(["zstd", "-q", "-c", "--", tar])
            with ZipFile(temp / "issue-78-v2-B0-1.zip", "w") as archive:
                archive.writestr("B0-1.tar.zst", blob)
                archive.writestr("B0-1.sha256", hashlib.sha256(blob).hexdigest() + "  B0-1.tar.zst\n")
            # Standard CI can use a shallow checkout with no frozen runner blob.
            # Only the runner loader is replaced; extraction and identity checks
            # use the registered v2 inputs and the real archive format.
            with patch("collect_village_baseline_revision.load_runner", return_value=runner):
                result = collect(temp, plan_path, Path(runner.__file__), REPO)
                parallel = collect(temp, plan_path, Path(runner.__file__), REPO, jobs=3)
            self.assertEqual(json.dumps(parallel), json.dumps(result))
            self.assertEqual(result["issue_78_gate"], "failed")
            self.assertFalse(result["merchant_capacity_configuration_matches_design"])
            self.assertFalse(result["household_labor_configuration_matches_design"])
            self.assertEqual((result["technical_passes"], result["economic_passes"]), (0, 0))
            rows = {row["seed"]: row for row in result["runs"]}
            self.assertEqual(len(rows), 10)
            self.assertEqual(rows["42"]["technical_status"], "incomplete")
            self.assertEqual(rows["42"]["observed_contiguous_exports"], 1)
            self.assertNotIn("last_committed_day", rows["42"])
            self.assertEqual(rows["7"]["technical_status"], "invalid")
            self.assertGreaterEqual(rows["7"]["reason"].find("SHA-256"), 0)
            self.assertEqual(rows["1"]["technical_status"], "invalid")
            self.assertIn("run index does not match", rows["1"]["reason"])
            self.assertEqual(rows["17"]["technical_status"], "missing")

            # The file name alone must not promote a v2 archive: v3 kept the
            # baseline bytes but changed the executable and plan identities.
            shutil.copyfile(temp / "issue-78-v2-B0-42.zip", temp / "issue-78-v3-B0-42.zip")
            with patch("collect_village_baseline_revision.load_runner", return_value=runner):
                newer = collect(temp, REPO / "validation/village-v3/plan.json", Path(runner.__file__), REPO)
            self.assertEqual(newer["schema"], "maes.village-baseline-collection.v3")
            self.assertEqual(newer["technical_passes"], 0)
            self.assertEqual(newer["mandatory_economic_status"], "unassessed")
            self.assertEqual(newer["issue_78_gate"], "failed")
            mandatory = next(row for row in newer["runs"] if row["seed"] == "42")
            self.assertEqual(mandatory["technical_status"], "invalid")
            self.assertIn("run index does not match", mandatory["reason"])

    def test_rejects_noncanonical_paths_and_links_before_extraction(self):
        with TemporaryDirectory() as workspace:
            for name in ("issue-78/../evidence.json", "issue-78/./evidence.json", "issue-78//evidence.json"):
                with self.subTest(name=name), self.assertRaises(ValueError):
                    regular_tar_member(tarfile.TarInfo(name), workspace)
            link = tarfile.TarInfo("issue-78/link")
            link.type = tarfile.SYMTYPE
            link.linkname = "baseline/run-index.json"
            with self.assertRaises(ValueError):
                regular_tar_member(link, workspace)

    def test_cli_rejects_nonfrozen_runner_without_creating_result(self):
        with TemporaryDirectory() as directory:
            temp = Path(directory)
            output = temp / "status.json"
            process = subprocess.run([sys.executable, "-B", REPO / "scripts/validation/collect_village_baseline_revision.py",
                                      "--runner", __file__, "--evidence", temp, "--out", output],
                                     capture_output=True, text=True)
            self.assertEqual(process.returncode, 2)
            self.assertIn("experiment runner differs from the frozen plan", process.stderr)
            self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
