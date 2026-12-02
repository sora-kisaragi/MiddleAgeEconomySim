#!/usr/bin/env python3
"""Collect prerequisite evidence from one Release simulator and CTest build."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from xml.etree import ElementTree

from village_journal import Kind, Wire, command, frames, opening


REQUIRED = {
    "V03": ("RuntimeCashTest.ActualDailyEntryKeepsFixedTotalAcrossProductionTaxWagesAndPurchases",
            "ConfiguredVillageTest.FourPersonAccountingFixtureMatchesEveryOpeningAndClosingAccount"),
    "V04": ("QuotedTradeTest.ExistingMaterialPurchaseProcessingWholesaleAndRetailShareOneLedger",
            "ToolLifecycleTest.ProductionProcessingAndTransfersUseTheSameToolIdsAndGoodsHistory"),
    "V05": ("PrimaryProductionTest.SimulateDayUsesTheConfiguredPrimaryPlanAndPaidLaborBoundary",
            "PrimaryProductionTest.OldToolBreaksAndNewlyAcquiredToolHelpsOnlyTomorrow",
            "CirculationLifeTest.ActualFoodSelectsNextCapacityWithoutChangingToday"),
    "V06": ("MerchantHandlingTest.ConfiguredDayReservesRoomForSalesWhenRestocking",
            "MerchantPolicyTest.UsesLatestIntentRevisionsInSevenDaysAndInventoryPreferenceChangesTarget",
            "PersonalityTest.DesignVectorForSeed42AndPerson17"),
    "V07": ("LoanLedgerTest.EachDailyCumulativeDifferenceAddsToExactThirtyDayInterestWithNoCashCollection",
            "LoanRepaymentTest.Day31DueDay32OverdueAndDay38FinalRecoveryThenForgiveness",
            "LoanRepaymentRuntimeTest.ActualDailyPathRecoversAndWritesOffWithoutCreatingNewOverdueLoans"),
    "V08": ("FiscalLedgerTest.WageAndDistributionShareLifetimeRemainderAcrossDayBoundary",
            "FiscalLedgerTest.BudgetPriorityPartialSupportAndUnmetAmountsAreRecorded",
            "FiscalLedgerTest.PublicWageIsGrossBudgetExpenseAndTaxCannotReplenishSameDayBudget"),
    "V09": ("MerchantPolicyTest.CostsAndPriceRegulationProduceTheSpecifiedClosingBoundary",
            "QuotedTradeTest.PublishedQuoteIsImmutableAndNewDayCanHaveDifferentPrice"),
    "V10": ("PurchaseIntentTest.BreadAndWheatShareNeedBudgetAndDoNotRepeatOnResendOrNewStoreAttempt",
            "PurchaseIntentTest.ReplanningReplacesUnfilledAlternativeDemandAcrossStoresInsteadOfAddingBoth",
            "DecisionDriverTest.RejectionThenPartialRetainOneIntentAndReplayTheCommittedChoices"),
    "V11": ("QuotedTradeTest.QuantityAndAmountOverflowNeverPublishOneSide",
            "QuotedTradeTest.EveryFaultBoundaryPreservesTradeHistoryCashInventoryResultAndEventId",
            "SettlementJournalTest.FailureAtEveryPublicationBoundaryReplaysOnlyCompleteRecords",
            "MockModelPolicyTest.UnknownSettlementAfterModelAcceptanceNeverCallsFallback"),
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def trace_evidence(path):
    commands = {}
    applied = {}
    days = 0
    market_handling = False
    for frame in frames(path):
        data = Wire(frame.payload)
        if frame.kind == Kind.OPENING:
            market_handling = "merchant-handling.v1" in opening(data)["extensions"]
        elif frame.kind == Kind.COMMAND:
            result = command(data, market_handling)
            commands[result["id"]] = (result["clock"], result["result"][1])
        elif frame.kind == Kind.COMMIT:
            days += 1
        elif frame.kind == Kind.DECISION:
            _kind, day, phase, sequence, _actor = data.integers(5)
            _run, decision, _hash, _candidate, _reason, outcome = (data.text() for _ in range(6))
            command_id = data.optional(data.unsigned)
            data.finished()
            if outcome in ("APPLIED", "PARTIAL") and command_id is not None:
                expected = int(outcome == "PARTIAL")
                if commands.get(command_id) != ((day, phase, sequence), expected):
                    raise ValueError(f"decision {decision} differs from its recorded settlement")
                applied[str(phase)] = applied.get(str(phase), 0) + 1
    if days != 3 or not {"3", "7", "8"} <= applied.keys():
        raise ValueError("fixed CLI did not commit employment, restocking, and household settlements")
    return {"committed_days": days, "applied_decisions_by_phase": applied,
            "journal_sha256": digest(path)}


def record(out, status, **fields):
    data = {"schema": "maes.village-readiness.v1", "status": status, **fields}
    (out / "readiness.json").write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


def verify(args):
    build = args.build.resolve(strict=True)
    binary = args.binary.resolve(strict=True)
    if binary.parent != build or binary.name != "MiddleAgeEconomySim":
        raise ValueError("the simulator must be the product of the specified CTest build")
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if not re.search(r"^CMAKE_BUILD_TYPE:STRING=Release$", cache, re.MULTILINE):
        raise ValueError("the prerequisite tests require a Release build")
    help_result = subprocess.run([binary, "--help"], capture_output=True, text=True, check=True)
    revisions = re.findall(r"^build_revision=([^\r\n]+)$", help_result.stdout + help_result.stderr, re.MULTILINE)
    if revisions != [args.revision]:
        raise ValueError("the simulator was built from a different revision")
    listing = subprocess.run([args.ctest, "--test-dir", args.build, "--show-only=json-v1"],
                             capture_output=True, text=True, check=True)
    discovered = {row["name"] for row in json.loads(listing.stdout)["tests"]}
    required = {case for cases in REQUIRED.values() for case in cases}
    missing = sorted(required - discovered)
    if missing:
        record(args.out, "unassessed", missing=missing)
        return 2
    test_result = args.out / "ctest.xml"
    with (args.out / "ctest.txt").open("x", encoding="utf-8") as log:
        suite = subprocess.run([args.ctest, "--test-dir", args.build, "--output-on-failure", "--no-tests=error",
                                "--output-junit", test_result.resolve()],
                               stdout=log, stderr=subprocess.STDOUT, check=False)
    ctest_hash = digest(args.out / "ctest.txt")
    if not test_result.is_file():
        record(args.out, "unassessed", error="CTest produced no execution evidence",
               test_exit_status=suite.returncode, ctest_sha256=ctest_hash)
        return 2
    results = {row.attrib["name"]: row for row in ElementTree.parse(test_result).iter("testcase")}
    unexecuted = sorted(name for name in required if name not in results
                        or results[name].attrib.get("status") in ("disabled", "notrun")
                        or results[name].find("skipped") is not None)
    junit_hash = digest(test_result)
    if unexecuted:
        record(args.out, "unassessed", missing_completed_tests=unexecuted,
               test_exit_status=suite.returncode, ctest_sha256=ctest_hash, junit_sha256=junit_hash)
        return 2
    passed = {name for name, row in results.items() if row.attrib.get("status") == "run"
              and all(row.find(kind) is None for kind in ("failure", "error", "skipped"))}
    if suite.returncode or required - passed:
        record(args.out, "failed", test_exit_status=suite.returncode, failed_required_tests=sorted(required - passed),
               ctest_sha256=ctest_hash, junit_sha256=junit_hash)
        return 1

    run = args.out / "rule-policy"
    argv = [args.binary, "--scenario", "village-fixture", "--days", "3", "--run-dir", run]
    with (args.out / "simulation.txt").open("x", encoding="utf-8") as log:
        subprocess.run(argv, stdout=log, stderr=subprocess.STDOUT, check=True)
    config = json.loads((run / "config.json").read_text(encoding="utf-8"))
    if config["code_revision"] != args.revision:
        raise ValueError("the simulator was built from a different revision")
    audit_path = args.out / "independent"
    subprocess.run([sys.executable, "-B", Path(__file__).with_name("audit_village_run.py"),
                    "--run", run, "--out", audit_path], stdout=subprocess.DEVNULL, check=True)
    evidence = trace_evidence(run / "journal.bin")
    manifest = json.loads((run / "manifest.json").read_text(encoding="utf-8"))
    record(args.out, "foundations-verified", code_revision=args.revision, seed=config["seed"],
           build_sha256=digest(args.binary), ctest_sha256=ctest_hash,
           tests=len(passed), junit_sha256=junit_hash, independent_audit_sha256=digest(audit_path / "audit.json"),
           config_sha256=digest(run / "config.json"), manifest_sha256=digest(run / "manifest.json"),
           exit_reason=manifest["exit_reason"], last_committed_day=manifest["last_committed_day"],
           acceptance_groups=REQUIRED, **evidence)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--ctest", default="ctest")
    args = parser.parse_args()
    try:
        args.out.mkdir()
    except OSError as error:
        parser.exit(2, f"village readiness: {error}\n")
    try:
        return verify(args)
    except (ValueError, KeyError, OSError, ElementTree.ParseError, subprocess.CalledProcessError) as error:
        record(args.out, "unassessed", error=str(error))
        return 2


if __name__ == "__main__":
    sys.exit(main())
