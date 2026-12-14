#!/usr/bin/env python3
"""Visual regression check for Stellar's main views (macOS).

Launches build/stellar-ide against a fresh scratch workspace and an empty config folder, opens each
view with STELLAR_IDE_ACTIONS, captures it with STELLAR_IDE_CAPTURE, shrinks it to 900px wide, and
compares it with tests/visual/baseline/<view>.png. A view fails when more than 0.5% of its pixels
moved by more than 24 levels in any channel (twinkling stars and clocks stay under that).

    python3 tests/visual/check.py             compare every view
    python3 tests/visual/check.py --update    accept the current look as the baseline
    python3 tests/visual/check.py chat remote  only these views

Needs Vulkan (MoltenVK) to render, so it is not part of ctest. Differences are written as
<view>-current.png next to a scratch copy of the baseline, and the paths are printed.
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BASELINE = os.path.join(ROOT, "tests", "visual", "baseline")
BINARY = os.path.join(ROOT, "build", "stellar-ide")

# view name → the actions that open it (after the opening is skipped)
VIEWS = {
    "chat": [],
    "activity": ["activity.open"],
    "tesseract": ["nav.canvas"],
    "missions": ["nav.workflows"],
    "compare": ["nav.compare"],
    "settings": ["nav.settings"],
    "remote": ["nav.remote"],
    "agents": ["nav.agents"],
    "review": ["nav.review"],
    "files": ["nav.files"],
    "knowledge": ["nav.knowledge"],
    "worktrees": ["nav.worktrees"],
}


def read_bmp(path):
    """(width, height, rows of RGB bytes) from a 24- or 32-bit uncompressed BMP, top row first."""
    with open(path, "rb") as handle:
        data = handle.read()
    offset = struct.unpack_from("<I", data, 10)[0]
    width, height = struct.unpack_from("<ii", data, 18)
    bits = struct.unpack_from("<H", data, 28)[0]
    step = bits // 8
    stride = (width * step + 3) & ~3
    rows = []
    for y in range(abs(height)):
        start = offset + y * stride
        row = data[start:start + width * step]
        rows.append(bytes(c for i in range(0, len(row), step) for c in (row[i + 2], row[i + 1], row[i])))
    if height > 0:
        rows.reverse()
    return width, abs(height), rows


def to_bmp(png, bmp):
    subprocess.run(["sips", "-s", "format", "bmp", png, "--out", bmp], check=True, capture_output=True)


def capture(view, actions, workspace, config, out_png):
    # Rendered offscreen (RAVEN_HEADLESS): no window appears on the screen, and the size is fixed.
    script = os.path.join(os.path.dirname(config), f"{view}.script")
    with open(script, "w") as steps:
        steps.write("action splash.skip\nwait 30\n")
        for action in actions:
            steps.write(f"action {action}\nwait 10\n")
        steps.write("settle 2\n")
    env = dict(os.environ, XDG_CONFIG_HOME=config, RAVEN_STATE_DIR=os.path.join(os.path.dirname(config), "raven-state"),
               RAVEN_HEADLESS="1", RAVEN_SIZE="1280x800", RAVEN_SCALE="1", RAVEN_SCRIPT=script, RAVEN_SNAP=out_png)
    subprocess.run([BINARY, "--workspace", workspace, "--theme", "earth"], env=env, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
    subprocess.run(["sips", "-Z", "900", out_png], check=True, capture_output=True)


def difference(a_png, b_png, scratch):
    a_bmp, b_bmp = os.path.join(scratch, "a.bmp"), os.path.join(scratch, "b.bmp")
    to_bmp(a_png, a_bmp)
    to_bmp(b_png, b_bmp)
    wa, ha, ra = read_bmp(a_bmp)
    wb, hb, rb = read_bmp(b_bmp)
    if (wa, ha) != (wb, hb):
        return 1.0
    changed = 0
    for row_a, row_b in zip(ra, rb):
        for i in range(0, len(row_a), 3):
            if max(abs(row_a[i] - row_b[i]), abs(row_a[i + 1] - row_b[i + 1]), abs(row_a[i + 2] - row_b[i + 2])) > 24:
                changed += 1
    return changed / (wa * ha)


def main(argv):
    update = "--update" in argv
    names = [a for a in argv if not a.startswith("--")] or list(VIEWS)
    if not os.path.exists(BINARY):
        sys.exit("Build Stellar first: cmake --build build")
    os.makedirs(BASELINE, exist_ok=True)
    scratch = tempfile.mkdtemp(prefix="stellar-visual-")
    workspace = os.path.join(scratch, "visual-workspace")
    config = os.path.join(scratch, "config")
    os.makedirs(workspace)
    with open(os.path.join(workspace, "README.md"), "w") as readme:
        readme.write("# Visual check workspace\n")
    subprocess.run(["git", "init", "-q", workspace], check=True)
    failures = []
    for name in names:
        current = os.path.join(scratch, f"{name}-current.png")
        capture(name, VIEWS[name], workspace, config, current)
        baseline = os.path.join(BASELINE, f"{name}.png")
        if update or not os.path.exists(baseline):
            shutil.copyfile(current, baseline)
            print(f"{name}: baseline {'updated' if update else 'created'}")
            continue
        changed = difference(baseline, current, scratch)
        verdict = "ok" if changed <= 0.005 else "CHANGED"
        print(f"{name}: {verdict} ({changed:.2%} of pixels differ)")
        if verdict != "ok":
            shutil.copyfile(baseline, os.path.join(scratch, f"{name}-baseline.png"))
            failures.append((name, current))
    if failures:
        print("\nCompare these with their -baseline.png beside them; if the change is intended, run with --update:")
        for name, current in failures:
            print("  " + current)
        sys.exit(1)
    shutil.rmtree(scratch, ignore_errors=True)


if __name__ == "__main__":
    main(sys.argv[1:])
