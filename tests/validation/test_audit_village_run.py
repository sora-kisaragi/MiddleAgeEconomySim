"""Run the audit and corruption probes against the real fixed village CLI."""

import csv
import hashlib
import json
import os
from pathlib import Path
from contextlib import closing
import shutil
import subprocess
import sys
import struct
import zlib
import tempfile
import unittest


REPOSITORY = Path(__file__).resolve().parents[2]
AUDIT = REPOSITORY / "scripts/validation/audit_village_run.py"
BINARY = Path(os.environ.get("MAES_SIMULATOR", REPOSITORY / "build/MiddleAgeEconomySim")).resolve()
sys.path.insert(0, str(AUDIT.parent))
from audit_village_run import Audit, rational
from village_journal import Wire, frames, opening


class SavedVillageAuditTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        cls.root = Path(cls.temp.name)
        cls.run_dir = cls.root / "run"
        subprocess.run([BINARY, "--scenario", "village-fixture", "--days", "1", "--run-dir", cls.run_dir],
                       check=True, capture_output=True)

    def execute(self, run):
        return subprocess.run([sys.executable, "-B", AUDIT, "--run", run], capture_output=True, text=True, check=False)

    def test_actual_committed_day(self):
        result = self.execute(self.run_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["last_committed_day"], "1")
        self.assertEqual(report["evidence_status"], "complete")
        self.assertEqual(report["days"][0]["cash"], "500")

    def test_final_life_window_has_inclusive_boundaries(self):
        with closing(frames(self.run_dir / "journal.bin")) as records:
            initial = opening(Wire(next(records).payload))
        config = json.loads((self.run_dir / "config.json").read_text(encoding="utf-8"))
        ledger = Audit(initial, config, None)
        actor = next(identifier for identifier, row in initial["actors"].items() if row["kind"] == 0)
        for day, window_total in ((335, 0), (336, 2), (365, 4), (366, 4)):
            with self.subTest(day=day):
                ledger.open_day = day
                ledger.capacities[(day, actor)] = 8
                ledger.meals[actor] = 2
                ledger.check_life({actor: (8, 2, 2, 2, 0, 0, 0, 8, 8, 4)}, None, {actor: 8})
                self.assertEqual(ledger.final_life_total[actor], window_total)
                self.assertEqual(ledger.final_life_need[actor], window_total)
        self.assertEqual(ledger.life_summary()[str(actor)], {
            "fulfilled": "8", "need": "8", "longest_fasting": "0",
            "final_30_fulfilled": "4", "final_30_need": "4",
        })
        self.assertEqual(rational(1, 3), {"numerator": "1", "denominator": "3", "display": "0.333333333333"})
        self.assertIsNone(rational(0, 0))

    def test_deltas_even_with_recomputed_manifest_hash(self):
        for name, file, field, expected in (
                ("cash", "actors.csv", "cash", "cash residual 1"),
                ("inventory", "inventory.csv", "quantity", "quantity residual 1"),
                ("interest", "actors.csv", "debt_interest", "debt_interest residual 1")):
            with self.subTest(name=name):
                case = self.root / name
                shutil.copytree(self.run_dir, case)
                relative = f"day-1/{file}"
                path = case / relative
                with path.open(encoding="utf-8", newline="") as source:
                    rows = list(csv.DictReader(source))
                rows[0][field] = str(int(rows[0][field]) + 1)
                with path.open("w", encoding="utf-8", newline="") as output:
                    writer = csv.DictWriter(output, fieldnames=list(rows[0]))
                    writer.writeheader()
                    writer.writerows(rows)
                manifest = case / "manifest.json"
                data = json.loads(manifest.read_text(encoding="utf-8"))
                for entry in data["files"]:
                    if entry["path"] == relative:
                        entry["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
                manifest.write_text(json.dumps(data), encoding="utf-8")
                result = self.execute(case)
                self.assertEqual(result.returncode, 1)
                self.assertIn("day 1", result.stderr)
                self.assertIn(expected, result.stderr)

    def test_manifest_omission_is_incomplete_evidence(self):
        case = self.root / "omitted"
        shutil.copytree(self.run_dir, case)
        manifest = case / "manifest.json"
        document = json.loads(manifest.read_text(encoding="utf-8"))
        document["files"] = [row for row in document["files"] if row["path"] != "config.json"]
        manifest.write_text(json.dumps(document), encoding="utf-8")
        result = self.execute(case)
        self.assertEqual(result.returncode, 1)
        self.assertIn("manifest omits required evidence: config.json", result.stderr)

    def test_unhandled_frame_after_commit_cannot_be_ignored(self):
        case = self.root / "frame-after-commit"
        shutil.copytree(self.run_dir, case)
        journal = case / "journal.bin"
        binary = journal.read_bytes()
        header_length = len(b"MAES-JOURNAL\x01")
        count = 0
        while header_length < len(binary):
            size = struct.unpack_from("<Q", binary, header_length)[0]
            header_length += 16 + size
            count += 1
        append = struct.pack("<QB", count + 1, 6) + b"invalid"
        header = struct.pack("<QI", len(append), zlib.crc32(append))
        with journal.open("ab") as target:
            target.write(header + struct.pack("<I", zlib.crc32(header)) + append)
        manifest = case / "manifest.json"
        document = json.loads(manifest.read_text(encoding="utf-8"))
        next(row for row in document["files"] if row["path"] == "journal.bin")["sha256"] = hashlib.sha256(journal.read_bytes()).hexdigest()
        manifest.write_text(json.dumps(document), encoding="utf-8")
        result = self.execute(case)
        self.assertEqual(result.returncode, 1)
        self.assertIn("truncated journal payload", result.stderr)

    def test_opening_assets_and_labels_are_tied_to_the_journal(self):
        for change in ("inventory", "label"):
            with self.subTest(change=change):
                case = self.root / f"opening-{change}"
                shutil.copytree(self.run_dir, case)
                config = case / "config.json"
                document = json.loads(config.read_text(encoding="utf-8"))
                if change == "inventory":
                    document["initial_inventory"].append({
                        "actor_id": "7", "product_id": "1", "quantity": "99", "book_value": "50"})
                else:
                    next(row for row in document["products"] if row["product_id"] == "3")["label"] = "木材"
                config.write_text(json.dumps(document, ensure_ascii=False), encoding="utf-8")
                manifest = case / "manifest.json"
                data = json.loads(manifest.read_text(encoding="utf-8"))
                next(row for row in data["files"] if row["path"] == "config.json")["sha256"] = hashlib.sha256(config.read_bytes()).hexdigest()
                manifest.write_text(json.dumps(data), encoding="utf-8")
                result = self.execute(case)
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("day 0", result.stderr)
                self.assertIn("opening inventory" if change == "inventory" else "opening product labels", result.stderr)

    def test_uncommitted_day_never_appears_in_metrics(self):
        case = self.root / "uncommitted"
        shutil.copytree(self.run_dir, case)
        shutil.copytree(case / "day-1", case / "day-2")
        result = self.execute(case)
        self.assertEqual(result.returncode, 1)
        self.assertIn("uncommitted or unexported day present: 2", result.stderr)


if __name__ == "__main__":
    unittest.main()
