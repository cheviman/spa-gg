"""Checks tools/compare_steps.py: a watch made from the reference itself must match, and a watch with one field
changed at one step must be refused at that step and field.

    py tests/check_compare_steps.py TOOL   (TOOL: the compare_steps.py to check)
"""
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
REF = HERE / "build" / "ref" / "zone1_steps.txt"
FIRST, STEPS = 865, 30


def main():
    tool = sys.argv[1]
    ref = {int(line.split()[0]): bytes.fromhex(line.split()[1]) for line in REF.read_text().splitlines() if line.strip()}
    failures = []

    def watch_lines(change=None):
        lines, frame = [], 100
        for k in range(STEPS + 1):
            record = bytearray(ref[FIRST + 2 * k])
            if change and change[0] == k:
                record[change[1]] ^= 0x01
            for _ in range(2):          # each step's snapshot shows on 2 frames, as in the runner
                lines.append(f"{frame} {(k & 0xFF):02X}{record.hex().upper()}")
                frame += 1
        return "\n".join(lines) + "\n"

    def run(text):
        with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as handle:
            handle.write(text)
        result = subprocess.run([sys.executable, tool, str(REF), handle.name, "--first", str(FIRST), "--steps", str(STEPS)],
                                capture_output=True, text=True)
        Path(handle.name).unlink()
        return result

    good = run(watch_lines())
    if good.returncode != 0 or f"all {STEPS} steps match" not in good.stdout:
        failures.append(f"identical watch: exit {good.returncode}, output {good.stdout[-300:]!r} {good.stderr[-300:]!r}")
    for step, offset, field in ((5, 0x18, "GndSpeed"), (12, 0x13, "X"), (20, 0x0B, "Flags"), (1, 0x02, "State")):
        bad = run(watch_lines((step, offset)))
        lines = [line for line in bad.stdout.splitlines() if line.startswith("step ")]
        if bad.returncode != 1 or not lines or not lines[0].startswith(f"step {step} ") or field not in lines[0] \
                or f"first mismatch at step {step} " not in bad.stdout:
            failures.append(f"{field} changed at step {step}: exit {bad.returncode}, output {bad.stdout[-400:]!r}")
    short = run("\n".join(watch_lines().splitlines()[:20]) + "\n")
    if short.returncode != 1 or "only 9 steps in WATCH" not in short.stdout:
        failures.append(f"short watch: exit {short.returncode}, output {short.stdout[-300:]!r}")
    print("\n".join(failures) if failures else "compare_steps: all checks pass")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
