"""Checks tools/make_chain_test.py (or the file given) on a made-up trace: py tests/check_make_chain_test.py [SCRIPT]"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

script = Path(sys.argv[1] if len(sys.argv) > 1 else "tools/make_chain_test.py").resolve()
problems = []
with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    lines, chains = [], [(0, 3), (1, 2), (2, 4)]
    for c, length in chains:
        for k in range(length):
            before = bytes((c * 16 + k + b) & 0xFF for b in range(76)).hex().upper()
            after = bytes((c * 16 + k + b + 1) & 0xFF for b in range(76)).hex().upper()
            lines.append(f"{c} {k} {0x10 + k:02X} {k:02X} {0xA0 + 2 * k:02X} {-5 + c * 100} {before} {after}")
    (folder / "trace.txt").write_text("\n".join(lines) + "\n")
    out_c, out_ref = folder / "sub" / "t.c", folder / "sub2" / "r.txt"
    run = subprocess.run([sys.executable, script, folder / "trace.txt", "--chains", "2", "-o", out_c, "--ref", out_ref],
                         capture_output=True, text=True)
    if run.returncode:
        problems.append(f"exit {run.returncode}: {run.stderr[-500:]}")
    else:
        c = out_c.read_text()
        for want in ["#define TEST_FIRST 1", "#define TEST_STEPS 5", "const unsigned int test_steps = 5;",
                     "const unsigned char test_chains = 2;", "test_chain_start[2]", "test_record[2][76]",
                     "test_pad[5][2]", "test_camera_x[5]", "test_timer[5]"]:
            if want not in c:
                problems.append(f"C file lacks {want!r}")
        def body(name):
            m = re.search(re.escape(name) + r"[^=]*=\s*\{(.*?)\};", c, re.S)
            return re.findall(r"-?0x[0-9A-Fa-f]+|-?\d+", m.group(1)) if m else None
        def ints(values):
            return [int(v, 16) if "x" in v.lower() else int(v) for v in values]
        if (v := body("test_chain_start")) is None or ints(v) != [0, 3]:
            problems.append(f"test_chain_start {v}")
        rec = body("test_record")
        if rec is None or ints(rec) != [(0 + b) & 0xFF for b in range(76)] + [(16 + b) & 0xFF for b in range(76)]:
            problems.append("test_record wrong")
        if (v := body("test_pad")) is None or ints(v) != [0x10, 0, 0x11, 1, 0x12, 2, 0x10, 0, 0x11, 1]:
            problems.append(f"test_pad {v}")
        if (v := body("test_camera_x")) is None or ints(v) != [-5, -5, -5, 95, 95]:
            problems.append(f"test_camera_x {v}")
        if (v := body("test_timer")) is None or ints(v) != [0xA0, 0xA2, 0xA4, 0xA0, 0xA2]:
            problems.append(f"test_timer {v}")
        ref = out_ref.read_text().splitlines()
        want_ref = ["1 " + lines[0].split()[6] + " 0000"]
        for i, line in enumerate(lines[:5]):
            f = line.split()
            want_ref.append(f"{3 + 2 * i} {f[7]} {f[2]}{f[3]}")
        if ref != want_ref:
            problems.append(f"REF wrong: {ref[:2]} ... want {want_ref[:2]}")
        if "2 chains, 5 steps" not in run.stdout:
            problems.append(f"stdout {run.stdout!r}")
    few = subprocess.run([sys.executable, script, folder / "trace.txt", "--chains", "5", "-o", out_c, "--ref", out_ref],
                         capture_output=True, text=True)
    if few.returncode != 1 or "only 3 chains" not in few.stderr:
        problems.append(f"5 chains of 3: exit {few.returncode} {few.stderr!r}")
print("\n".join(problems) if problems else "make_chain_test: all checks pass")
sys.exit(1 if problems else 0)
