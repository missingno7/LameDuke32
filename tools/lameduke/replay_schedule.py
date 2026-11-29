"""Inspect or export the accepted DOSBox-X attract playback frame schedule.

The DOS harness drives a real timer ISR at rendered frame boundaries. It holds
timer IRQs when totalclock is ahead of lockclock and requests IRQ0 at the frame
edge while totalclock <= lockclock. This tool preserves the observed frame,
demo cursor, clocks, request count and ISR-entry count as replay inputs; it does
not synthesize lockclock or suppress renderer calls.
"""
import argparse
import csv
import json
from pathlib import Path


def read(path):
    rows = []
    columns = ("frame", "cursor", "totalclock", "lockclock", "irq_requests", "irq_entries")
    with path.open(newline="", encoding="utf-8") as f:
        reader = csv.DictReader((line for line in f if not line.startswith("#")), delimiter="\t")
        if tuple(reader.fieldnames or ()) != columns:
            raise ValueError(f"{path}: expected columns {' '.join(columns)}")
        for row_number, row in enumerate(reader, start=2):
            if None in row:
                raise ValueError(f"{path}: row {row_number} has extra fields")
            parsed = {}
            for key in columns:
                value = row.get(key)
                if value is None or not value.strip():
                    raise ValueError(f"{path}: row {row_number} is missing {key}")
                try:
                    parsed[key] = int(value, 10)
                except ValueError as error:
                    raise ValueError(f"{path}: row {row_number} has invalid {key}: {value!r}") from error
            if parsed["frame"] != len(rows) + 1:
                raise ValueError(f"{path}: row {row_number} has nonconsecutive frame {parsed['frame']}")
            if rows and parsed["cursor"] < rows[-1]["cursor"]:
                raise ValueError(f"{path}: row {row_number} moves the demo cursor backwards")
            if parsed["irq_requests"] < parsed["irq_entries"]:
                raise ValueError(f"{path}: row {row_number} has more timer entries than requests")
            rows.append(parsed)
    if not rows:
        raise ValueError(f"{path}: schedule has no frames")
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("schedule", type=Path)
    p.add_argument("--output", type=Path)
    a = p.parse_args()
    rows = read(a.schedule)
    result = {"source": str(a.schedule.resolve()), "frames": len(rows),
              "cursor": [rows[0]["cursor"], rows[-1]["cursor"]],
              "timer_edge_rule": "at each nextpage return, request IRQ0 while totalclock <= lockclock; let the original ISR update both clocks",
              "rows": rows}
    encoded = json.dumps(result, indent=2) + "\n"
    if a.output:
        a.output.parent.mkdir(parents=True, exist_ok=True)
        a.output.write_text(encoded, encoding="utf-8")
    print(encoded, end="")


if __name__ == "__main__":
    main()
