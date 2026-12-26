"""Verify Q65 replays independently of the UE solver. Python 3.10+, standard library."""
import argparse
import csv
import json
import math
import sys
import zipfile
from pathlib import Path


def local_delta(a, b, q):
    """Project the world segment onto the three axes of the parent."""
    dx, dy, dz = (v - u for u, v in zip(a, b, strict=True))
    x, y, z, w = q
    if not abs(math.hypot(*q) - 1) < 1e-5:
        raise ValueError("Invalid rotation")
    return (
        dx*(1-2*(y*y+z*z)) + dy*2*(x*y+w*z) + dz*2*(x*z-w*y),
        dx*2*(x*y-w*z) + dy*(1-2*(x*x+z*z)) + dz*2*(y*z+w*x),
        dx*2*(x*z+w*y) + dy*2*(y*z-w*x) + dz*(1-2*(x*x+y*y)),
    )


def check(folder, writer):
    with (folder / "passport.json").open(encoding="utf-8-sig") as file:
        rest = json.load(file)["initialPose"]
    parents = {2: "thigh_L", 3: "shin_L", 6: "thigh_R", 7: "shin_R"}
    offsets = {j: local_delta(rest[j]["p_mm"], rest[j+1]["p_mm"], rest[j]["q_xyzw"])
               for j in parents}
    trials = [(name, seconds) for name, seconds in
              (("up", 2), ("down", 2), ("cross", 2), ("stairs", 3),
               ("edge", 1), ("deck", 12), ("jump", 3)) for _ in range(3)]
    trials += [("interact", 8), ("clearance", 3), ("materials", 4), ("sequence", 7)]
    total = failures = 0
    worst = 0.0
    for hz in (30, 60, 120):
        with zipfile.ZipFile(folder / f"inputs-{hz}.zip") as archive:
            if len(archive.namelist()) != len(trials):
                raise ValueError("Incomplete trial set")
            for idx, (name, seconds) in enumerate(trials):
                key = f"{name}-{idx:02d}"
                frames = json.loads(archive.read(f"course-{hz}-{key}.json"))["frames"]
                if len(frames) != hz * seconds:
                    raise ValueError(f"{key} at {hz} Hz has the wrong duration")
                peak, bad = (-1.0, 0, ""), 0
                for n, frame in enumerate(frames):
                    pose = frame["result"]
                    if len(pose) != 79 or frame["frame"] != n+1 or not all(map(math.isfinite, pose[:70])):
                        raise ValueError(f"Invalid frame {key} {n}")
                    distances = []
                    for j, label in parents.items():
                        i = 7*j
                        actual = local_delta(pose[i:i+3], pose[i+7:i+10], pose[i+3:i+7])
                        distances.append((math.dist(actual, offsets[j]), n, label))
                    error = max(distances)
                    peak = max(peak, error)
                    bad += error[0] > 0.1
                writer.writerow((hz, key, len(frames), bad, f"{peak[0]:.10f}", *peak[1:]))
                total += len(frames)
                failures += bad
                worst = max(worst, peak[0])
    print(f"{total} frames, {failures} above 0.1 mm, peak {worst:.10f} mm", file=sys.stderr)
    return int(failures > 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage3", type=Path, help="Stage3 folder with passport and replay archives")
    args = parser.parse_args()
    report = csv.writer(sys.stdout, lineterminator="\n")
    report.writerow(("hz", "trial", "frames", "failed_frames", "max_error_mm", "frame_index", "segment"))
    sys.exit(check(args.stage3, report))
