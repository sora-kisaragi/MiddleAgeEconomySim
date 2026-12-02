#!/usr/bin/env python3
"""Assemble the village acceptance decisions from identified experiment evidence."""

import argparse
import json
from pathlib import Path
from xml.etree import ElementTree

from compare_village_replays import NativeReport, archived_report_rows
from run_village_faults import BOUNDARY_TESTS, metadata
from run_village_suite import digest, matrix, read_json, verify_plan
from verify_village_readiness import REQUIRED


GATES = {
    "V01": (("B0/42 economics",), (78,)),
    "V02": (("reproduction",), (81,)),
    "V03": (("readiness V03", "all formal run audits"), (75, 76, 78, 79, 80)),
    "V04": (("readiness V04", "all formal run audits"), (75, 76, 78, 79, 80)),
    "V05": (("readiness V05", "shocks"), (76, 79)),
    "V06": (("readiness V06", "all B0 economics"), (76, 78)),
    "V07": (("readiness V07", "policy"), (76, 80)),
    "V08": (("readiness V08", "all B0 economics", "policy"), (76, 78, 80)),
    "V09": (("readiness V09", "policy"), (76, 80)),
    "V10": (("readiness V10", "all formal run audits"), (75, 76, 78, 79, 80)),
    "V11": (("readiness V11", "faults"), (76, 83)),
    "V12": (("shocks", "policy"), (79, 80)),
    "V13": (("all formal run audits", "faults"), (75, 78, 79, 80, 83)),
    "V14": (("all B0 economics", "performance", "visual"), (77, 78, 82)),
    "V15": (("visual",), (77, 84)),
    "V16": (("faults", "reproduction"), (81, 83)),
}
FAULTS = {"invalid_options", "invalid_csv_destination", "existing_run_preserved", "failed_html_and_regeneration",
          "mixed_run", "truncated_day_commit", "interrupted", "fault_boundaries"}
REPORT_PROOFS = {"desktop_1280", "desktop_768", "print_pdf", "opening_365", "opening_3650", "numeric_comparison"}


def collapse(statuses):
    values = set(statuses)
    if "failed" in values:
        return "failed"
    return "passed" if values == {"passed"} else "unassessed"


def has_expected_layout(index, scheduled):
    return [(row["id"], row["condition"], row["seed"], row["days"]) for row in index["runs"]] == [
        (run.identifier, run.condition, run.seed, run.days) for run in scheduled]


class AcceptanceEvidence:
    def __init__(self, root, plan_path, plan, baseline):
        self.root = root
        self.plan_revision = plan["build_revision"]
        self.plan_sha256 = digest(plan_path)
        self.profile_sha256 = digest(baseline)
        self.binary_sha256 = plan["binary_sha256"]
        self.assessments = {}
        self.formal_run_archives = {}

    def document(self, name, relative, schema, *, require_plan=True, revision_field="code_revision"):
        target = (self.root / relative).resolve()
        if not target.is_relative_to(self.root):
            raise ValueError(f"evidence path leaves its directory: {relative}")
        if not target.is_file():
            return None
        data = read_json(target)
        if data["schema"] != schema or data[revision_field] != self.plan_revision or (
                require_plan and data["plan_sha256"] != self.plan_sha256):
            raise ValueError(f"evidence is bound to another format or experiment: {relative}")
        self.assessments[name]["files"].append({"name": relative, "sha256": digest(target),
                                               "run_id": data.get("run_id"), "seed": data.get("seed")})
        return data

    def evidence_file(self, name, relative, expected=None):
        target = (self.root / relative).resolve(strict=True)
        if not target.is_relative_to(self.root) or not target.is_file():
            raise ValueError(f"invalid underlying evidence file: {relative}")
        actual = digest(target)
        if expected is not None and expected != actual:
            raise ValueError(f"underlying evidence hash differs: {relative}")
        self.assessments[name]["files"].append({"name": relative, "sha256": actual})
        return target

    def junit_cases(self, name, relative, expected):
        source = self.evidence_file(name, relative, expected)
        return {row.attrib["name"] for row in ElementTree.parse(source).iter("testcase")
                if row.attrib.get("status") == "run"
                and all(row.find(kind) is None for kind in ("failure", "error", "skipped"))}

    def native_report_matches(self, name, location, archive, days, statuses, expected=None):
        path = self.evidence_file(name, location, expected)
        source = (self.root / archive).resolve(strict=True)
        if not source.is_relative_to(self.root) or not source.is_dir():
            raise ValueError(f"invalid report source archive: {archive}")
        manifest = read_json(self.evidence_file(name, f"{archive}/manifest.json"))
        if (manifest["last_committed_day"], manifest["last_exported_day"],
            manifest["simulation_status"], manifest["output_status"]) != (str(days), str(days), *statuses):
            return False
        files = {entry["path"]: entry["sha256"] for entry in manifest["files"]}
        for day in range(1, days + 1):
            for item in ("day.json", "actors.csv"):
                relative = f"day-{day}/{item}"
                self.evidence_file(name, f"{archive}/{relative}", files[relative])
        report = NativeReport()
        report.feed(path.read_text(encoding="utf-8"))
        return report.status == statuses and report.rows == archived_report_rows(source, days)

    def set_result(self, name, check):
        self.assessments[name] = {"status": "unassessed", "files": []}
        try:
            self.assessments[name]["status"] = check(name)
        except (KeyError, OSError, TypeError, ValueError, ElementTree.ParseError) as error:
            self.assessments[name]["evidence_error"] = str(error)

    def readiness(self):
        name = "readiness V03"
        self.assessments[name] = {"status": "unassessed", "files": []}
        completed = set()
        try:
            data = self.document(name, "readiness/readiness.json", "maes.village-readiness.v1", require_plan=False)
            if data and data["status"] == "foundations-verified":
                completed = self.junit_cases(name, "readiness/ctest.xml", data["junit_sha256"])
                for path, field in (("ctest.txt", "ctest_sha256"), ("independent/audit.json", "independent_audit_sha256"),
                                    ("rule-policy/config.json", "config_sha256"),
                                    ("rule-policy/manifest.json", "manifest_sha256"), ("rule-policy/journal.bin", "journal_sha256")):
                    self.evidence_file(name, f"readiness/{path}", data[field])
        except (KeyError, OSError, TypeError, ValueError, ElementTree.ParseError) as error:
            for gate in range(3, 12):
                self.assessments[f"readiness V{gate:02d}"] = {"status": "unassessed", "files": [],
                                                             "evidence_error": str(error)}
            return
        files = self.assessments[name]["files"]
        for gate in ("V03", "V04", "V05", "V06", "V07", "V08", "V09", "V10", "V11"):
            status = "unassessed"
            if data and data["status"] == "failed":
                status = "failed"
            elif (data and data["status"] == "foundations-verified" and data["build_sha256"] == self.binary_sha256
                  and data["last_committed_day"] == "3" and data["exit_reason"] == "finished"
                  and data["acceptance_groups"].get(gate) == list(REQUIRED[gate])
                  and set(REQUIRED[gate]) <= completed):
                status = "passed"
            self.assessments[f"readiness {gate}"] = {"status": status, "files": files}

    def formal_runs(self, name):
        relative = "matrix/run-index.json"
        index = self.document(name, relative, "maes.village-run-index.v1")
        if index is None:
            return "unassessed"
        if (index["suite"] != "acceptance" or index.get("binary_sha256") != self.binary_sha256
                or index.get("baseline_sha256") != self.profile_sha256
                or not has_expected_layout(index, matrix("acceptance"))):
            raise ValueError("the formal index does not enumerate the fixed 80 runs")
        patterns = []
        for row in index["runs"]:
            if row["state"] == "abnormal":
                patterns.append("failed")
                continue
            if (row["state"], row.get("last_committed_day"), row.get("last_exported_day"), row.get("exit_reason")) != (
                    "complete", 365, 365, "finished"):
                patterns.append("unassessed")
                continue
            run = row["id"]
            proof = self.document(name, f"matrix/{run}/audit/audit.json", "maes.village-audit.v1", require_plan=False)
            if proof is None:
                patterns.append("unassessed")
                continue
            identity = (proof["run_id"], proof["condition"], proof["seed"], proof["source_config_sha256"],
                        proof["journal_sha256"])
            if identity != (run, row["condition"], row["seed"], self.profile_sha256, row["journal_sha256"]):
                raise ValueError(f"formal audit does not describe its source run: {run}")
            self.evidence_file(name, f"matrix/{run}/{run}/manifest.json", row["manifest_sha256"])
            self.evidence_file(name, f"matrix/{run}/{run}/journal.bin", row["journal_sha256"])
            paths = proof["table_sha256"]
            for table in ("actors.csv", "daily.csv", "intents.csv", "loans.csv", "products.csv"):
                table_path = (self.root / f"matrix/{run}/audit/{table}").resolve()
                if not table_path.is_relative_to(self.root) or not table_path.is_file() or digest(table_path) != paths[table]:
                    raise ValueError(f"audit table is missing or differs: {run}/{table}")
            if (proof["evidence_status"], proof["simulation_status"], proof["output_status"],
                proof["last_committed_day"], proof["last_exported_day"], proof["exit_reason"]) == (
                    "complete", "complete", "complete", "365", "365", "finished"):
                self.formal_run_archives[run] = row["journal_sha256"]
                patterns.append("passed")
            else:
                patterns.append("unassessed")
        return collapse(patterns)

    def economy(self, name, *, standard):
        requested = [run for run in matrix("baseline") if run.seed == "42"] if standard else matrix("baseline")
        statuses = []
        for run in requested:
            row = self.document(name, f"economy/{run.identifier}.json", "maes.village-economy.v1",
                                revision_field="build_revision")
            if row is None:
                statuses.append("unassessed")
                continue
            if (row["seed"], row["run_id"], row["source_config_sha256"]) != (run.seed, run.identifier, self.profile_sha256):
                raise ValueError(f"economic proof describes another run: {run.identifier}")
            journal = self.formal_run_archives.get(run.identifier)
            if journal is not None and row["journal_sha256"] != journal:
                raise ValueError(f"economic proof does not describe the audited archive: {run.identifier}")
            state = row["economic_status"]
            if (row["last_committed_day"], row["exit_reason"]) != ("365", "finished") or state not in ("passed", "failed"):
                statuses.append("unassessed")
            else:
                statuses.append(state if standard else "passed")
        return collapse(statuses)

    def comparisons(self, name):
        statuses = []
        for run in matrix(name):
            proof = self.document(name, f"interventions/{run.identifier}.json", "maes.village-intervention-evidence.v1")
            if proof is None:
                statuses.append("unassessed")
                continue
            if (proof["condition"], proof["seed"], proof["source_config_sha256"]) != (run.condition, run.seed, self.profile_sha256):
                raise ValueError(f"intervention proof describes another run: {run.identifier}")
            journal = self.formal_run_archives.get(run.identifier)
            if journal is not None and proof["trial_journal_sha256"] != journal:
                raise ValueError(f"intervention proof does not describe the audited archive: {run.identifier}")
            if (proof["formal_scope"] is not True or proof["reached_formal_duration"] is not True
                    or proof["last_committed_day"] != "365" or proof["exit_reason"] != "finished"):
                statuses.append("unassessed")
                continue
            regulation = proof["regulation"]
            statuses.append("passed" if run.condition not in ("PMIN", "PFIX") or (
                regulation and regulation["status"] == "verified") else "unassessed")
        return collapse(statuses)

    def reproduction(self, name):
        statuses = []
        for run in matrix("repro"):
            proof = self.document(name, f"reproduction/{run.identifier}.json", "maes.village-reproduction.v1")
            if proof is None:
                statuses.append("unassessed")
                continue
            if (proof["condition"], proof["seed"], proof["profile_sha256"]) != (run.condition, run.seed, self.profile_sha256):
                raise ValueError(f"reproduction proof describes another run: {run.identifier}")
            report = proof.get("regenerated")
            restore = proof.get("recovery", {})
            if proof["status"] == "different":
                statuses.append("failed")
            elif (proof["status"] == "same" and proof["last_committed_day"] == 365
                  and proof["exit_reason"] == "finished" and report and len(report) == 2
                  and report[0]["daily_rows_sha256"] == report[1]["daily_rows_sha256"]
                  and set(restore) == {"reference", "repeat"}
                  and all(row["last_committed_day"] == "365" and row["exit_code"] == 0 for row in restore.values())):
                statuses.append("passed")
            else:
                statuses.append("unassessed")
        return collapse(statuses)

    def performance(self, name):
        index = self.document(name, "performance/run-index.json", "maes.village-run-index.v1")
        if index is None:
            return "unassessed"
        if (index["suite"] != "performance" or index["binary_sha256"] != self.binary_sha256
                or index["baseline_sha256"] != self.profile_sha256
                or not has_expected_layout(index, matrix("performance")) or not index.get("performance_host")):
            raise ValueError("performance index does not match the full frozen profile")
        statuses = []
        for row in index["runs"]:
            if row["state"] != "complete":
                statuses.append("failed" if row["state"] == "abnormal" else "unassessed")
                continue
            if row["id"].endswith("-warmup"):
                continue
            self.evidence_file(name, f"performance/{row['id']}/{row['id']}/manifest.json", row["manifest_sha256"])
            self.evidence_file(name, f"performance/{row['id']}/report.html", row["report_sha256"])
            relative = f"performance/{row['id']}/resources.json"
            source = (self.root / relative).resolve()
            if not source.is_relative_to(self.root) or not source.is_file():
                statuses.append("unassessed")
                continue
            raw_hash = digest(source)
            if raw_hash != row["resource_observations_sha256"]:
                raise ValueError(f"performance evidence hash differs for {row['id']}")
            proof = read_json(source)
            self.assessments[name]["files"].append({"name": relative, "sha256": raw_hash, "run_id": row["id"]})
            checks = {"wall", "peak_tree_rss", "output_size"}
            checks |= {"daily_p95", "daily_max"} if row["days"] == 365 else {"observed_rss_growth"}
            if (proof["schema"] != "maes.village-resource-observations.v1" or proof["scope"] != "formal-duration"
                    or len(proof["daily_export_timing_ms"]) != row["days"]):
                statuses.append("unassessed")
            else:
                statuses.append(collapse(proof["checks"].get(key, "unassessed") for key in checks))
        return collapse(statuses)

    def faults(self, name):
        proof = self.document(name, "faults/faults-index.json", "maes.village-faults.v1")
        if proof is None:
            return "unassessed"
        if proof["binary_sha256"] != self.binary_sha256 or proof["baseline_sha256"] != self.profile_sha256:
            raise ValueError("faults are recorded against another engine or profile")
        if proof["status"] == "verification_failed":
            return "failed"
        cases = proof["cases"]
        if proof["status"] != "expected_faults_detected" or set(cases) != FAULTS:
            return "unassessed"
        for path, expected in proof["original_sha256"].items():
            self.evidence_file(name, f"faults/original/{path}", expected)
        if not {"config.json", "manifest.json", "journal.bin"} <= proof["original_sha256"].keys():
            return "unassessed"
        boundary = cases["fault_boundaries"]
        completed = self.junit_cases(name, "faults/boundary-ctest.xml", boundary["junit_sha256"])
        if boundary["exit_code"] != 0 or set(boundary["passed"]) != set(BOUNDARY_TESTS) or completed != set(BOUNDARY_TESTS):
            return "failed"
        html = cases["failed_html_and_regeneration"]
        self.evidence_file(name, "faults/partial.bin", cases["truncated_day_commit"]["copied_journal_sha256"])
        self.evidence_file(name, "faults/interrupted/journal.bin", cases["interrupted"]["journal_sha256"])
        self.evidence_file(name, "faults/mixed/config.json")
        observations = (("invalid", cases["invalid_options"]), ("failed-csv", cases["invalid_csv_destination"]),
                        ("reused", cases["existing_run_preserved"]), ("failed-html", html["failure"]),
                        ("report-only", html["regeneration"]), ("mixed-run", cases["mixed_run"]),
                        ("truncated-tail", cases["truncated_day_commit"]), ("interrupt-report", cases["interrupted"]["report"]))
        for label, row in observations:
            for stream in ("stdout", "stderr"):
                target = self.evidence_file(name, f"faults/{label}.{stream}.txt")
                if metadata(target.read_text(encoding="utf-8")) != row[stream]:
                    return "failed"
        cancelled = cases["interrupted"]
        truncated = cases["truncated_day_commit"]
        stopped_day = cancelled["last_committed_day"]
        if (cases["invalid_options"]["exit_code"] != 2 or cases["invalid_csv_destination"]["exit_code"] != 1
                or cases["existing_run_preserved"]["exit_code"] == 0 or html["failure"]["exit_code"] != 4
                or html["regeneration"]["exit_code"] != 0 or cases["mixed_run"]["exit_code"] != 4
                or truncated["exit_code"] != 0 or truncated["stdout"].get("last_committed_day") != "2"
                or truncated["stdout"].get("incomplete_day") != "3" or truncated["stdout"].get("partial_tail") != "yes"
                or cancelled["exit_code"] != 143 or cancelled["exit_reason"] != "manual stop"
                or type(stopped_day) is not int or not 1 <= stopped_day < 1000
                or cancelled["report"]["exit_code"] != 0 or cancelled["report"]["stdout"].get("included_days") != str(stopped_day)):
            return "failed"
        if not self.native_report_matches(name, "faults/rebuilt.html", "faults/original", 3,
                                          ("complete", "complete"), html["rebuilt_sha256"]):
            return "failed"
        if not self.native_report_matches(name, "faults/interrupted.html", "faults/interrupted", stopped_day,
                                          ("partial", "complete")):
            return "failed"
        return "passed"

    def visual(self, name):
        proof = self.document(name, "reports/report-verification.json", "maes.village-offline-report-verification.v1")
        if proof is None:
            return "unassessed"
        if proof["status"] == "failed":
            return "failed"
        runs = {run.identifier for run in matrix("acceptance")} | {"B0-42-3650"}
        kinds = set()
        for supported in proof["artifacts"]:
            relative = supported["name"]
            location = (self.root / relative).resolve()
            if not location.is_relative_to(self.root) or not location.is_file():
                return "unassessed"
            if digest(location) != supported["sha256"]:
                raise ValueError(f"visual observation file checksum differs: {relative}")
            kinds.add(supported["kind"])
            self.assessments[name]["files"].append(supported)
        if (proof["status"] == "passed" and set(proof["verified_run_ids"]) == runs
                and set(proof["viewport_widths"]) == {768, 1280}
                and proof["printed_pdf_verified"] is True and proof["browser_errors"] == 0
                and proof["network_requests"] == 0 and 0 <= proof["opening_seconds_365"] <= 5
                and 0 <= proof["opening_seconds_3650"] <= 5 and REPORT_PROOFS <= kinds
                and proof["browser_version"]):
            return "passed"
        return "unassessed"

    def acceptance(self):
        self.readiness()
        self.set_result("all formal run audits", self.formal_runs)
        self.set_result("B0/42 economics", lambda name: self.economy(name, standard=True))
        self.set_result("all B0 economics", lambda name: self.economy(name, standard=False))
        self.set_result("shocks", self.comparisons)
        self.set_result("policy", self.comparisons)
        self.set_result("reproduction", self.reproduction)
        self.set_result("performance", self.performance)
        self.set_result("faults", self.faults)
        self.set_result("visual", self.visual)
        result = {}
        for gate, (required, issues) in GATES.items():
            status = collapse(self.assessments[case]["status"] for case in required)
            result[gate] = {"status": status, "required_evidence": required,
                            "related_issues": [f"https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/{i}" for i in issues]}
        return {"schema": "maes.village-acceptance.v1", "status": collapse(row["status"] for row in result.values()),
                "code_revision": self.plan_revision, "plan_sha256": self.plan_sha256,
                "baseline_sha256": self.profile_sha256, "gates": result, "evidence": self.assessments}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        plan_file = args.plan.resolve(strict=True)
        plan, baseline = verify_plan(plan_file)
        result = AcceptanceEvidence(args.evidence.resolve(strict=True), plan_file, plan, baseline).acceptance()
        with args.out.open("x", encoding="utf-8") as target:
            json.dump(result, target, indent=2, ensure_ascii=False)
            target.write("\n")
        return {"passed": 0, "failed": 1, "unassessed": 2}[result["status"]]
    except (OSError, KeyError, ValueError, TypeError) as error:
        parser.exit(2, f"village acceptance: {error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
