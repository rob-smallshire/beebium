#!/usr/bin/env python3
# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

"""Decode a returned tube-probe-trials.ssd into a report and a CSV file.

Usage: decode_results.py DISC_FILEPATH [OUTPUT_DIRPATH]

Reads R.INFO, R.VAL, R.PRB and R.BRK (key=value text) and the raw reads
D.V0 ... D.V7, prints a report with what the results say about Beebium's
model, and writes reads.csv (run, screen, tube, address, index, first read,
second read) to OUTPUT_DIRPATH (default: <disc name>-results next to the
disc).

Needs only the Python standard library and uvx on the PATH.
"""

import csv
import subprocess
import sys
from collections import Counter
from pathlib import Path

# T1's runs, in the order it makes them: screen, then Tube, then address.
RUNS = [(screen, tube, address)
        for screen in ("Mode 7", "Mode 0")
        for tube in ("internal", "external")
        for address in ("FEE0", "FEC0")]
PROBE_ROWS = [("m7int", "Mode 7, internal"), ("m7ext", "Mode 7, external"),
              ("m0int", "Mode 0, internal"), ("m0ext", "Mode 0, external")]


def read_file(disc_filepath, name):
    """Return the bytes of a file on the disc, or None if it is absent."""
    result = subprocess.run(
        ["uvx", "--from", "oaknut-disc>=12.10.0", "oaknut-disc", "cat", f"{disc_filepath}:{name}"],
        capture_output=True)
    if result.returncode != 0:
        return None
    return result.stdout


def parse_keys(data):
    values = {}
    for raw_line in (data or b"").split(b"\r"):
        line = raw_line.decode("ascii", "replace").strip("\n")
        if "=" in line:
            key, value = line.split("=", 1)
            values.setdefault(key, value)
    return values


def probe_passes(first, second):
    return ((first ^ 1) & second & 1) != 0


def report_reads(disc_filepath, output_dirpath):
    """T1: what an empty Tube reads. Returns {(tube, address): [run summaries]}."""
    print("\n1. What an empty Tube reads (256 probe-like pairs per run)")
    by_side = {}
    rows = []
    for index, (screen, tube, address) in enumerate(RUNS):
        data = read_file(disc_filepath, f"D.V{index}")
        if data is None or len(data) < 512:
            print(f"  {screen}, {tube:8} &{address}: not run")
            continue
        first, second = data[:256], data[256:512]
        passes = sum(probe_passes(a, b) for a, b in zip(first, second))
        counts = Counter(first) + Counter(second)
        top = ", ".join(f"&{value:02X} x{count}" for value, count in counts.most_common(4))
        print(f"  {screen}, {tube:8} &{address}: probe passes {passes:3}/256, "
              f"{len(counts):3} distinct values; most common {top}")
        by_side.setdefault((tube, address), []).append((passes, counts))
        rows.extend((index, screen, tube, address, i, a, b)
                    for i, (a, b) in enumerate(zip(first, second)))
    if rows:
        csv_filepath = output_dirpath / "reads.csv"
        with csv_filepath.open("w", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["run", "screen", "tube", "address", "index", "first", "second"])
            writer.writerows(rows)
        print(f"  (every read is in {csv_filepath})")
    return by_side


def report_probe(values):
    print("\n2. MOS 3.20's probe at 40 points through the frame (8 tries each)")
    totals = {}
    for key, title in PROBE_ROWS:
        digits = values.get(key)
        if digits is None:
            print(f"  {title}: not run")
            continue
        total = sum(int(d) for d in digits)
        totals[key] = total
        print(f"  {title}: {digits}  total {total}/320")
    return totals


def verdict(by_side, totals, breaks):
    print("\nWhat this says")
    print("  Beebium reads &FF from an empty external Tube and the last video fetch from the")
    print("  empty internal socket, as measured on real Masters, and keeps the 6845 running")
    print("  through Break. Its internal probe passes about a quarter of the time in tests 1")
    print("  and 2, and it gives Break A no hang, Break B no hang in test 3.")
    for tube in ("internal", "external"):
        runs = by_side.get((tube, "FEE0"))
        if not runs:
            continue
        passes = sum(p for p, _ in runs)
        values = sum((c for _, c in runs), Counter())
        if len(values) == 1:
            (value,) = values
            print(f"  The {tube} Tube reads a constant &{value:02X} with nothing fitted: it does not")
            print("  follow the video, so the probe can never pass there.")
        elif passes == 0:
            print(f"  The {tube} Tube's reads vary but never pass the probe.")
        else:
            print(f"  The {tube} Tube's reads vary and pass the probe {passes} times in "
                  f"{256 * len(runs)}:")
            print("  while a program runs, the probe can find a Tube that is not there.")
    controls = sum((c for (tube, address), runs in by_side.items() if address == "FEC0"
                    for _, c in runs), Counter())
    if controls:
        kind = "a constant" if len(controls) == 1 else f"{len(controls)} different values"
        print(f"  Undecoded &FEC0 (the control) reads {kind}.")
    if totals:
        if sum(totals.values()) == 0:
            print("  Test 2: the MOS probe never passed with nothing fitted.")
        else:
            print(f"  Test 2: the MOS probe passed {sum(totals.values())} times in "
                  f"{320 * len(totals)}.")
    if breaks:
        if breaks.get("break_b", "").startswith("not run"):
            print(f"  Test 3: Break A {breaks.get('break_a')}; Break B was not run: the CMOS lost")
            print("  TUBE in the power cycle after A (a flat CMOS battery?).")
        elif breaks.get("break_b"):
            print(f"  Test 3: Break A {breaks.get('break_a')}, Break B {breaks.get('break_b')}.")
        else:
            print(f"  Test 3: {breaks.get('break_a')}.")


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    disc_filepath = Path(sys.argv[1]).resolve()
    if not disc_filepath.exists():
        sys.exit(f"{disc_filepath} does not exist.")
    output_dirpath = (Path(sys.argv[2]) if len(sys.argv) > 2
                      else disc_filepath.with_name(disc_filepath.stem + "-results"))
    output_dirpath.mkdir(parents=True, exist_ok=True)

    print(f"Master 128 Tube probe trials: results from {disc_filepath.name}")
    info = parse_keys(read_file(disc_filepath, "R.INFO"))
    if not info:
        sys.exit("The disc holds no results (R.INFO is missing).")
    cmos = ", ".join(f"byte {n} &{int(info.get(f'cmos{n}', '0')):02X}" for n in (5, 15, 16))
    cmos += " (TUBE)" if int(info.get("cmos15", "0")) & 1 else " (NOTUBE)"
    print(f"  MOS type {info.get('mos_type')}; probe at &E375 "
          f"{'as MOS 3.20' if info.get('probe_e375_as_3_20') == '1' else 'DIFFERS from MOS 3.20'}; "
          f"Tube flag {info.get('tube_flag')}; CMOS: {cmos}")
    by_side = report_reads(disc_filepath, output_dirpath)
    totals = report_probe(parse_keys(read_file(disc_filepath, "R.PRB")))
    breaks = parse_keys(read_file(disc_filepath, "R.BRK"))
    print("\n3. Break with workspace &0C00-&0D9E set to pass the probe on Beebium")
    if breaks and not breaks.get("break_b"):
        print(f"  {breaks.get('break_a')}")
    elif breaks:
        for part in ("a", "b"):
            print(f"  {part.upper()}: {breaks.get('break_' + part)} "
                  f"(OSBYTE &FD after it: {breaks.get('break_type_' + part)})")
    else:
        print("  not finished")
    verdict(by_side, totals, breaks)


if __name__ == "__main__":
    main()
