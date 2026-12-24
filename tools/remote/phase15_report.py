#!/usr/bin/env python3
"""Extract graphics memory pressure per nvshim log session, without game data."""
import argparse
import csv
import re
import sys


def sessions(lines):
    row = None
    for line in lines:
        match = re.match(r"^\[(\d+)\] (.*)", line)
        if not match:
            continue
        ms, message = int(match[1]), match[2]
        if message.startswith("==== shim log open, instance "):
            if row:
                yield row
            row = dict(vxd="", shim="", last_ms=0, cap_mib="", peak_reserved_mib=0,
                       peak_sampled_used_mib="", first_denial_ms="", denied_min=0,
                       heap_fail_lines=0, first_live_objects="", first_live_mib="",
                       packed_min=0, traps=0, timeouts=0, detached=0)
        if not row:
            continue
        if ms != 0xffffffff:
            row["last_ms"] = ms
        if "trap" in message.lower():
            row["traps"] += 1
        if "timeout" in message.lower():
            row["timeouts"] += 1
        label, _, value = message.rpartition(" ")
        if not re.fullmatch(r"[0-9a-fA-F]{8}", value):
            continue
        n = int(value, 16)
        if message.startswith("vxd build / shim build "):
            row["vxd"] = int(label.split()[-1], 16)
            row["shim"] = n
        elif message.startswith("gart: cap MiB / set by "):
            row["cap_mib"] = int(label.split()[-1], 16)
        elif message.startswith(("gart slabs/total bytes ", "gart allocs/used/slabs bytes ")):
            row["peak_reserved_mib"] = max(row["peak_reserved_mib"], n / 2**20)
            if message.startswith("gart allocs/used/"):
                used = int(label.split()[-1], 16)
                row["peak_sampled_used_mib"] = max(row["peak_sampled_used_mib"] or 0,
                                                        round(used / 2**20, 3))
        elif message.startswith("gart: cap reached "):
            if row["first_denial_ms"] == "":
                row["first_denial_ms"] = ms
            if message.startswith("gart: cap reached total/need/count "):
                row["denied_min"] = max(row["denied_min"], n)
            else:
                row["denied_min"] += 1
        elif message.startswith("bo_new FAIL heap full "):
            row["heap_fail_lines"] += 1
        elif message.startswith("heap full: live BOs n/bytes ") and row["first_live_objects"] == "":
            row["first_live_objects"] = int(label.split()[-1], 16)
            row["first_live_mib"] = n / 2**20
        elif message.startswith("gart: small color count/bytes/vm "):
            row["packed_min"] = max(row["packed_min"], int(message.split()[-3], 16))
        elif message.startswith("wgl: DllMain DETACH "):
            row["detached"] = 1
    if row:
        yield row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log")
    parser.add_argument("--shim", type=int)
    args = parser.parse_args()
    writer = None
    with open(args.log, encoding="latin1") as stream:
        for row in sessions(stream):
            if args.shim is not None and row["shim"] != args.shim:
                continue
            if not writer:
                writer = csv.DictWriter(sys.stdout, fieldnames=row.keys(), lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
    if writer is None:
        parser.error("No matching shim log sessions")


if __name__ == "__main__":
    main()
