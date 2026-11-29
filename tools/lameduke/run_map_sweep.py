"""Check that each original playable v5 map loads in the native port."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess


# The original prototype's playable version-5 set. L9 and M8 are v4 files;
# the two WAR maps are playable aliases documented by the reconstruction.
MAPS = tuple([f"L{i}" for i in range(1, 9)] + [f"M{i}" for i in range(1, 8)] +
             [f"N{i}" for i in range(1, 9)] + [f"O{i}" for i in range(1, 5)] + ["WAR1", "WAR2"])


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe", type=Path, required=True)
    p.add_argument("--assets", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    exe, assets, output = a.exe.resolve(), a.assets.resolve(), a.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    exe_hash = sha256(exe)
    results = []
    for map_name in MAPS:
        candidate = assets / f"{map_name}.MAP"
        if not candidate.is_file():
            p.error(f"missing playable map: {candidate}")
        userdir = output / map_name
        userdir.mkdir(parents=True, exist_ok=True)
        cmd = [str(exe), "--headless", "--data", str(assets), "--userdir",
               str(userdir), "--load-map", candidate.name, "--validate-map"]
        run = subprocess.run(cmd, capture_output=True, text=True)
        result = {"map": map_name, "map_file": str(candidate.resolve()),
                  "map_sha256": sha256(candidate), "ok": run.returncode == 0,
                  "exit_code": run.returncode, "stdout": run.stdout, "stderr": run.stderr}
        results.append(result)
        if run.returncode:
            break
    report = {"executable": str(exe), "executable_sha256": exe_hash,
              "assets": str(assets), "maps_expected": list(MAPS), "maps_completed": len(results),
              "passed": sum(r["ok"] for r in results), "results": results}
    path = output / "map-sweep.json"
    path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(path)
    if report["passed"] != len(MAPS):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
