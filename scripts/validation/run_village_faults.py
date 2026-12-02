"""Exercise fault handling on disposable copies of a fixed village archive."""

from contextlib import closing
import json
from pathlib import Path
import re
import shutil
import signal
import subprocess
import time
from xml.etree import ElementTree

from audit_village_run import audit, sha256
from village_journal import EVENT, FRAME_HEADER, MAGIC, Kind, frames


BOUNDARY_TESTS = (
    "CliScenario.Csv",
    "CliScenario.Journal",
    "CliScenario.RunOutput",
    "CliScenario.RunReport",
    "CliScenario.StopReasons",
    "SettlementJournalTest.FailureAtEveryPublicationBoundaryReplaysOnlyCompleteRecords",
    "SettlementJournalTest.PreservesCommittedDayAndCompleteCommandsOfNextIncompleteDay",
)


def write_json(path, value):
    with path.open("x", encoding="utf-8") as output:
        json.dump(value, output, indent=2)
        output.write("\n")


def metadata(text):
    return dict(line.split("=", 1) for line in text.splitlines() if "=" in line)


def source_files(folder):
    return {str(path.relative_to(folder)): sha256(path) for path in sorted(folder.rglob("*")) if path.is_file()}


def call(out, name, argv):
    try:
        result = subprocess.run(argv, capture_output=True, text=True, timeout=60, check=False)
    except subprocess.TimeoutExpired as error:
        raise ValueError(f"fault case timed out: {name}") from error
    (out / f"{name}.stdout.txt").write_text(result.stdout, encoding="utf-8")
    (out / f"{name}.stderr.txt").write_text(result.stderr, encoding="utf-8")
    return {"argv": [str(value) for value in argv], "exit_code": result.returncode,
            "stdout": metadata(result.stdout), "stderr": metadata(result.stderr)}


def require(check, message):
    if not check:
        raise ValueError(message)


def truncate_final_commit(original, target):
    kept = len(MAGIC)
    last_day = 0
    with closing(frames(original)) as records:
        for frame in records:
            size = FRAME_HEADER.size + EVENT.size + len(frame.payload)
            if frame.kind == Kind.COMMIT:
                last_day = int.from_bytes(frame.payload[:8], "little")
                if last_day == 3:
                    # Truncate the body of Day 3's commit, keeping earlier commands intact.
                    kept += size - 1
                    break
            kept += size
    require(last_day == 3, "source archive was not committed through day 3")
    with original.open("rb") as source, target.open("xb") as copied:
        remaining = kept
        while remaining:
            data = source.read(min(65536, remaining))
            if not data:
                raise ValueError("source journal ended while producing the fault copy")
            copied.write(data)
            remaining -= len(data)


def interrupt_run(binary, out):
    folder = out / "interrupted"
    args = [binary, "--scenario", "village-fixture", "--days", "1000", "--run-dir", folder]
    with ((out / "interrupt.stdout.txt").open("x", encoding="utf-8") as stdout,
          (out / "interrupt.stderr.txt").open("x", encoding="utf-8") as stderr):
        child = subprocess.Popen(args, stdout=stdout, stderr=stderr, text=True)
        try:
            deadline = time.monotonic() + 15
            while not (folder / "day-1").is_dir():
                if child.poll() is not None or time.monotonic() >= deadline:
                    raise ValueError("could not inject an interrupt after a committed day")
                time.sleep(.005)
            child.send_signal(signal.SIGTERM)
            code = child.wait(timeout=15)
        finally:
            if child.poll() is None:
                child.kill()
                child.wait()
    independent = audit(folder)
    last = int(independent["last_committed_day"])
    require(code == 143 and 1 <= last < 1000 and independent["evidence_status"] == "partial"
            and independent["last_exported_day"] == str(last),
            "interrupt did not preserve an exported prefix of committed days")
    report = call(out, "interrupt-report", [binary, "--regenerate-report", folder, "--report-out", out / "interrupted.html"])
    require(report["exit_code"] == 0 and report["stdout"].get("included_days") == str(last),
            "partial HTML did not show the same committed prefix")
    return {"argv": [str(value) for value in args], "exit_code": code, "last_committed_day": last,
            "journal_sha256": independent["journal_sha256"], "exit_reason": independent["exit_reason"],
            "report": report}


def boundary_tests(binary, out, ctest):
    build = binary.parent
    matcher = "^(" + "|".join(re.escape(test) for test in BOUNDARY_TESTS) + ")$"
    report = out / "boundary-ctest.xml"
    result = call(out, "boundary-ctest",
                  [ctest, "--test-dir", build, "-R", matcher, "--no-tests=error",
                   "--output-on-failure", "--output-junit", report])
    require(result["exit_code"] == 0 and report.is_file(), "a publication boundary test did not complete")
    passed = {row.attrib["name"] for row in ElementTree.parse(report).iter("testcase")
              if row.attrib.get("status") == "run"
              and all(row.find(kind) is None for kind in ("failure", "error", "skipped"))}
    require(passed == set(BOUNDARY_TESTS), "not all required publication boundary tests ran")
    return {**result, "passed": sorted(passed), "junit_sha256": sha256(report)}


def run_faults(args, plan, baseline):
    out = args.out
    out.mkdir()
    binary = args.binary
    outcomes = {}
    evidence = {"schema": "maes.village-faults.v1", "code_revision": plan["build_revision"],
                "binary_sha256": sha256(binary), "plan_sha256": sha256(args.plan),
                "baseline_sha256": sha256(baseline), "status": "unassessed", "cases": outcomes}
    try:
        invalid_path = out / "invalid"
        result = call(out, "invalid", [binary, "--scenario", "village-fixture", "--days", "0", "--run-dir", invalid_path])
        require(result["exit_code"] == 2 and not invalid_path.exists(), "invalid options created output")
        outcomes["invalid_options"] = result

        csv_path = out / "missing-csv-parent" / "not-created.csv"
        result = call(out, "failed-csv", [binary, "--scenario", "village-fixture", "--days", "3", "--csv", csv_path])
        require(result["exit_code"] == 1 and not csv_path.exists() and not csv_path.parent.exists(),
                "an invalid CSV destination was not rejected")
        outcomes["invalid_csv_destination"] = result

        original = out / "original"
        result = call(out, "source", [binary, "--scenario", "village-fixture", "--days", "3", "--run-dir", original])
        require(result["exit_code"] == 0, "the unfaulted control did not finish")
        independent = audit(original)
        require(independent["last_committed_day"] == "3" and independent["evidence_status"] == "complete",
                "the unfaulted control did not audit as three complete days")
        original_hashes = source_files(original)
        evidence["original_sha256"] = original_hashes
        evidence["control"] = {"last_committed_day": "3", "exit_reason": independent["exit_reason"],
                               "journal_sha256": independent["journal_sha256"]}

        reused = call(out, "reused", [binary, "--scenario", "village-fixture", "--days", "1", "--run-dir", original])
        require(reused["exit_code"] != 0 and original_hashes == source_files(original), "existing run was changed")
        outcomes["existing_run_preserved"] = reused

        blocked = out / "blocked.html"
        blocked.mkdir()
        result = call(out, "failed-html", [binary, "--regenerate-report", original, "--report-out", blocked])
        require(result["exit_code"] == 4 and result["stderr"].get("simulation_status") == "complete"
                and result["stderr"].get("report_status") == "failed" and not list(blocked.iterdir()),
                "report-only failure was not separated from successful calculation")
        rebuilt = out / "rebuilt.html"
        stub = binary.parent / "simulation_failure_cli"
        native_html = call(out, "report-only", [stub, "--regenerate-report", original, "--report-out", rebuilt])
        require(native_html["exit_code"] == 0 and native_html["stdout"].get("included_days") == "3",
                "report regeneration could not run without the simulation")
        outcomes["failed_html_and_regeneration"] = {"failure": result, "regeneration": native_html,
                                                      "rebuilt_sha256": sha256(rebuilt)}

        mixed = out / "mixed"
        shutil.copytree(original, mixed)
        configuration = mixed / "config.json"
        document = json.loads(configuration.read_text(encoding="utf-8"))
        document["run_id"] = "different-run"
        configuration.unlink()
        write_json(configuration, document)
        manifest_path = mixed / "manifest.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        next(row for row in manifest["files"] if row["path"] == "config.json")["sha256"] = sha256(configuration)
        manifest_path.unlink()
        write_json(manifest_path, manifest)
        wrong = out / "mixed.html"
        result = call(out, "mixed-run", [binary, "--regenerate-report", mixed, "--report-out", wrong])
        require(result["exit_code"] == 4 and not wrong.exists(), "a rehashed mismatched run produced HTML")
        try:
            audit(mixed)
        except ValueError as error:
            require("different runs" in str(error), "independent audit rejected the mixture for an unrelated reason")
            result["audit_diagnostic"] = str(error)
        else:
            raise ValueError("independent audit accepted a rehashed mismatched run")
        outcomes["mixed_run"] = result

        partial = out / "partial.bin"
        truncate_final_commit(original / "journal.bin", partial)
        partial_hash = sha256(partial)
        result = call(out, "truncated-tail", [binary, "--scenario", "village-fixture", "--recover-journal", partial])
        require(result["exit_code"] == 0 and result["stdout"].get("last_committed_day") == "2"
                and result["stdout"].get("incomplete_day") == "3" and result["stdout"].get("partial_tail") == "yes"
                and sha256(partial) == partial_hash, "recovery did not retain only the complete prefix in a truncated copy")
        outcomes["truncated_day_commit"] = {**result, "copied_journal_sha256": partial_hash}
        outcomes["interrupted"] = interrupt_run(binary, out)
        outcomes["fault_boundaries"] = boundary_tests(binary, out, args.ctest)
        require(original_hashes == source_files(original), "a fault case modified its source archive")
        evidence["status"] = "expected_faults_detected"
    except (OSError, ValueError, KeyError, TypeError, ElementTree.ParseError, subprocess.TimeoutExpired) as error:
        evidence["status"] = "verification_failed"
        evidence["error"] = str(error)
    write_json(out / "faults-index.json", evidence)
    return 0 if evidence["status"] == "expected_faults_detected" else 3
