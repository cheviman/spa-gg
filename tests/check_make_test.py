"""Checks tools/make_test.py: the C it writes holds REF's record at --first and the pad of each step after it.

    py tests/check_make_test.py TOOL
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REF = Path(__file__).resolve().parent.parent / "build" / "ref" / "zone1_steps.txt"


def numbers(text, name):
    found = re.search(name + r"\s*(\[[^\]]*\])+\s*=\s*\{(.*?)\};", text, re.S)
    if not found:
        return None
    return [int(value, 0) for value in re.findall(r"0x[0-9A-Fa-f]+|\d+", found.group(2))]


def main():
    ref = {int(line.split()[0]): line.split() for line in REF.read_text().splitlines() if line.strip()}
    failures = []
    for first, steps in ((865, 40), (901, 3), (1001, 200)):
        out = Path(tempfile.mkdtemp()) / "test_data.c"
        result = subprocess.run([sys.executable, sys.argv[1], str(REF), "--first", str(first), "--steps", str(steps), "-o", str(out)],
                                capture_output=True, text=True)
        if result.returncode != 0 or not out.exists():
            failures.append(f"{first}/{steps}: exit {result.returncode} {result.stderr[-300:]!r}")
            continue
        text = out.read_text()
        record = numbers(text, "test_record")
        pad = numbers(text, "test_pad")
        if record != list(bytes.fromhex(ref[first][1])):
            failures.append(f"{first}/{steps}: test_record is not REF's record at {first}")
        want = []
        for k in range(1, steps + 1):
            pad_bytes = bytes.fromhex(ref[first + 2 * k][2])
            want += [pad_bytes[0], pad_bytes[1]]
        if pad != want:
            failures.append(f"{first}/{steps}: test_pad differs (first values {pad[:6] if pad else pad} vs {want[:6]})")
        for name, value in (("TEST_FIRST", first), ("TEST_STEPS", steps)):
            if not re.search(rf"#define {name} {value}\b", text):
                failures.append(f"{first}/{steps}: no '#define {name} {value}'")
    bad = subprocess.run([sys.executable, sys.argv[1], str(REF), "--first", "1400", "--steps", "100", "-o",
                          str(Path(tempfile.mkdtemp()) / "x.c")], capture_output=True, text=True)
    if bad.returncode == 0:
        failures.append("steps past REF's last frame: exit 0, should fail")
    print("\n".join(failures) if failures else "make_test: all checks pass")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
