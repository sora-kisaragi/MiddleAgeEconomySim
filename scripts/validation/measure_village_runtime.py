"""Measure a simulator and report subprocess on the frozen Linux host."""

import math
import os
from collections import defaultdict
from pathlib import Path
import platform
import re
import resource
import statistics
import subprocess
import time

from village_journal import frames


POLL_SECONDS = 0.005
NANOSECONDS_PER_MILLISECOND = 1_000_000
KIB_PER_MIB = 1024


def host_record(destination, expected):
    destination = destination.resolve(strict=True)
    kernel = f"{platform.system()} {platform.release()} {platform.machine()}"
    cpus = len(os.sched_getaffinity(0))
    cpu = next((line.split(":", 1)[1].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
                if line.startswith("model name")), "")
    canonical_cpu = lambda name: re.sub(r"\((r|tm)\)", "", name.lower()).strip()
    memory = Path("/proc/meminfo").read_text()
    amount = re.search(r"^MemTotal:\s+(\d+)\s+kB$", memory, re.MULTILINE)
    if amount is None:
        raise ValueError("performance host does not report its memory size")
    total = int(amount.group(1))
    mounts = []
    for line in Path("/proc/self/mountinfo").read_text().splitlines():
        head, info = line.split(" - ", 1)
        part = Path(re.sub(r"\\([0-7]{3})", lambda match: chr(int(match[1], 8)), head.split()[4]))
        if destination.is_relative_to(part):
            mounts.append((len(part.parts), *info.split()[:2]))
    _, filesystem, device = max(mounts)
    observed = {"system": kernel, "cpu_model": cpu, "visible_logical_cpus": cpus, "memory_kib": total,
                "output_filesystem": filesystem, "guest_storage_device": device,
                "physical_storage_and_power_profile": None}
    for key, value in observed.items():
        matches = canonical_cpu(value) == canonical_cpu(expected[key]) if key == "cpu_model" else value == expected[key]
        if not matches:
            raise ValueError(f"performance host differs in {key}")
    return observed


def resident_tree(process):
    page_kib = os.sysconf("SC_PAGE_SIZE") // 1024
    report = {}
    children = defaultdict(list)
    for entry in Path("/proc").iterdir():
        if not entry.name.isdecimal():
            continue
        pid = int(entry.name)
        try:
            # The process name in parentheses may contain spaces or parentheses.
            fields = (entry / "stat").read_text().rpartition(")")[2].split()
            parent, resident = int(fields[1]), int(fields[21])
        except (OSError, ValueError, IndexError):
            continue
        report[pid] = resident * page_kib
        children[parent].append(pid)
    if process not in report:
        return None, set()
    pending = [process]
    seen = set()
    total = 0
    while pending:
        pid = pending.pop()
        if pid in seen:
            continue
        seen.add(pid)
        total += report[pid]
        pending.extend(children[pid])
    return total, seen


def nearest_rank(values, percentile):
    ordered = sorted(values)
    return ordered[math.ceil(percentile * len(ordered) / 100) - 1] if ordered else None


def over_limit(lower, upper, cap):
    if lower is not None and lower > cap:
        return "failed"
    if upper is not None and upper <= cap:
        return "passed"
    return "unassessed"


def full_bytes(root):
    return sum(path.stat().st_size for path in root.rglob("*") if path.is_file())


class RuntimeMeasurement:
    def __init__(self, run, work, days, formal_settings):
        self.run = run
        self.work = work
        self.expected_days = days
        self.formal_settings = formal_settings
        self.day_observations = []
        self.stage_seconds = {}
        self.peak_observed = None
        self.largest_tree = 0
        self.samples = 0

    def spawn(self, stage, argv, stdout, stderr, record_days=False):
        began = time.monotonic_ns()
        low_boundary = high_boundary = last_poll = began
        with subprocess.Popen(argv, stdout=stdout, stderr=stderr) as child:
            while True:
                result = child.poll()
                now = time.monotonic_ns()
                resident, observed_processes = resident_tree(os.getpid())
                if resident is not None:
                    self.peak_observed = max(self.peak_observed or 0, resident)
                self.largest_tree = max(self.largest_tree, len(observed_processes))
                self.samples += 1
                if record_days:
                    boundary_count = 0
                    found = len(self.day_observations) + 1
                    while found <= self.expected_days and (self.run / f"day-{found}").is_dir():
                        observed = time.monotonic_ns()
                        self.day_observations.append({
                            "day": found,
                            "duration_lower_ms": max(0, (last_poll - high_boundary) / NANOSECONDS_PER_MILLISECOND),
                            "duration_upper_ms": (observed - low_boundary) / NANOSECONDS_PER_MILLISECOND,
                            "observed_tree_rss_kib": None,
                        })
                        low_boundary, high_boundary = last_poll, observed
                        found += 1
                        boundary_count += 1
                    if boundary_count == 1 and result is None and child.pid in observed_processes:
                        self.day_observations[-1]["observed_tree_rss_kib"] = resident
                last_poll = now
                if result is not None:
                    break
                time.sleep(POLL_SECONDS)
        self.stage_seconds[stage] = (time.monotonic_ns() - began) / 1_000_000_000
        return subprocess.CompletedProcess(argv, result)

    def result(self, limits, complete):
        daily_p95 = {}
        daily_max = {}
        for bound in ("lower", "upper"):
            observations = [row[f"duration_{bound}_ms"] for row in self.day_observations]
            daily_p95[bound] = nearest_rank(observations, 95)
            daily_max[bound] = max(observations, default=None)

        peak_child = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
        peak_launcher = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        # These kernel peaks are cumulative across the launcher's children, so
        # they give a conservative ceiling for each sequential single-child run.
        peak_upper = peak_child + peak_launcher if self.largest_tree == 2 and self.peak_observed is not None else None
        bytes_logged = full_bytes(self.work)
        journal = self.run / "journal.bin"
        records = sum(1 for _ in frames(journal)) if complete and journal.is_file() else None
        duration = sum(self.stage_seconds.values())
        last_end = self.expected_days == 3650
        wall_limit = limits["maximum_seconds_3650"] if last_end else limits["maximum_seconds_365"]
        bytes_limit = limits["maximum_full_output_mib_3650"] if last_end else limits["maximum_full_output_mib_365"]
        growth = None
        if len(self.day_observations) == 3650:
            rss = [row["observed_tree_rss_kib"] for row in self.day_observations]
            if all(value is not None for value in rss[3620:3650] + rss[335:365]):
                growth = (statistics.median(rss[3620:3650]) - statistics.median(rss[335:365])) / KIB_PER_MIB
        enough_days = complete and len(self.day_observations) == self.expected_days
        eligible = self.formal_settings and enough_days and self.expected_days in (365, 3650)
        checks = {}
        if eligible:
            checks = {
                "wall": over_limit(duration, duration, wall_limit),
                "daily_p95": over_limit(daily_p95["lower"], daily_p95["upper"], limits["daily_p95_ms"])
                             if not last_end else "unassessed",
                "daily_max": over_limit(daily_max["lower"], daily_max["upper"], limits["daily_maximum_ms"])
                             if not last_end else "unassessed",
                "peak_tree_rss": over_limit(self.peak_observed, peak_upper, limits["peak_tree_rss_mib"] * KIB_PER_MIB),
                "output_size": over_limit(bytes_logged, bytes_logged, bytes_limit * KIB_PER_MIB * KIB_PER_MIB),
                "offline_display": "unassessed",
            }
            if last_end:
                # Day-export observations are not exact day-end kernel samples.
                # A whole-run ceiling can prove a trivial upper bound on growth.
                growth_upper = peak_upper / KIB_PER_MIB if peak_upper is not None else None
                checks["observed_rss_growth"] = over_limit(None, growth_upper, limits["late_median_growth_mib"])
        return {
            "schema": "maes.village-resource-observations.v1",
            "scope": "formal-duration" if eligible else "partial-or-fixture",
            "stages_seconds": self.stage_seconds,
            "simulation_and_html_seconds": duration,
            "daily_export_timing_ms": self.day_observations,
            "day_one_timing_starts_at_cli_launch": True,
            "daily_p95_ms": daily_p95,
            "daily_maximum_ms": daily_max,
            "peak_observed_process_tree_kib": self.peak_observed,
            "peak_single_child_and_launcher_upper_kib": peak_upper,
            "kernel_child_peak_kib": peak_child,
            "kernel_launcher_peak_kib": peak_launcher,
            "sample_count": self.samples,
            "observed_rss_growth_mib": growth,
            "output_bytes": bytes_logged,
            "journal_records": records,
            "journal_records_per_exported_day": records / len(self.day_observations)
                                               if records is not None and self.day_observations else None,
            "bytes_per_exported_day": bytes_logged / len(self.day_observations) if self.day_observations else None,
            "checks": checks,
        }
