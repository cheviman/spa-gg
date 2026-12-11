# tools/compare_steps.py — compare an emulator WATCH trace against a reference REF trace.
# Usage: py tools/compare_steps.py REF WATCH --first F [--steps N] [--fields NAME,NAME,...]
# Standard library only; sys.argv parsed by hand (no argparse).
#
# REF lines:  "FRAME RECHEX PADHEX"  (RECHEX = 152 hex chars = 76 bytes, PADHEX ignored)
# WATCH lines: "FRAME HEX"           (HEX = 154 hex chars = 77 bytes: byte 0 = step counter u8,
#                                     bytes 1..76 = record, same layout as REF's record)
#
# Steps: the counter of the first WATCH line is the start (no step). Walking the lines in order,
# whenever a line's counter differs from the previous line's, k += (new - old) & 0xFF, and that
# line's record is the snapshot after step k (jumps > 1 mean the skipped steps are missing:
# "step K: skipped" for each, counted as mismatches). The expected record of step k is REF's
# record at frame F + 2*k (if that frame is not in REF, stop comparing there and say so).
#
# Exit 0 when every compared step matches and none is missing, else 1.
import sys

FIELDS = [
    ("State",     0x00, 4),
    ("Flags",     0x0B, 1),
    ("Angle",     0x10, 1),
    ("XFrac",     0x11, 1),
    ("X",         0x12, 2),
    ("SprFlags",  0x14, 1),
    ("YFrac",     0x15, 1),
    ("Y",         0x16, 2),
    ("GndSpeed",  0x18, 2),
    ("SpeedX",    0x1A, 2),
    ("SpeedY",    0x1C, 2),
    ("AniScript", 0x1E, 4),
    ("AniTimer",  0x22, 2),
    ("AniSpeed",  0x24, 2),
    ("SprPal",    0x26, 1),
    ("CollPlane", 0x29, 1),
    ("RadiusX",   0x36, 1),
    ("RadiusY",   0x37, 1),
    ("Action",    0x49, 1),
    ("AniFrame",  0x4A, 1),
    ("AniTmr",    0x4B, 1),
]

FIELD_MAP = {name: (name, off, sz) for name, off, sz in FIELDS}


def parse_args(argv):
    if len(argv) < 3:
        sys.stderr.write(
            "usage: py tools/compare_steps.py REF WATCH --first F "
            "[--steps N] [--fields NAME,NAME,...]\n")
        sys.exit(2)

    ref_path = argv[1]
    watch_path = argv[2]
    first_frame = None
    steps_limit = None
    field_names = None

    i = 3
    while i < len(argv):
        a = argv[i]
        if a == "--first":
            if i + 1 >= len(argv):
                sys.stderr.write("--first requires a value\n")
                sys.exit(2)
            try:
                first_frame = int(argv[i + 1], 0)
            except ValueError:
                sys.stderr.write("--first: bad value %r\n" % argv[i + 1])
                sys.exit(2)
            i += 2
        elif a == "--steps":
            if i + 1 >= len(argv):
                sys.stderr.write("--steps requires a value\n")
                sys.exit(2)
            try:
                steps_limit = int(argv[i + 1], 0)
            except ValueError:
                sys.stderr.write("--steps: bad value %r\n" % argv[i + 1])
                sys.exit(2)
            i += 2
        elif a == "--fields":
            if i + 1 >= len(argv):
                sys.stderr.write("--fields requires a value\n")
                sys.exit(2)
            names = [n.strip() for n in argv[i + 1].split(",") if n.strip()]
            for n in names:
                if n not in FIELD_MAP:
                    sys.stderr.write("unknown field: %s\n" % n)
                    sys.exit(2)
            field_names = names
            i += 2
        else:
            sys.stderr.write("unknown argument: %s\n" % a)
            sys.exit(2)

    if first_frame is None:
        sys.stderr.write("--first is required\n")
        sys.exit(2)

    return ref_path, watch_path, first_frame, steps_limit, field_names


def load_ref(path):
    """frame -> record bytes (list of ints)."""
    ref = {}
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) < 2:
                continue
            frame = int(parts[0], 0)
            ref[frame] = list(bytes.fromhex(parts[1]))
    return ref


def load_watch(path):
    """list of (counter, record bytes) in file order."""
    entries = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) < 2:
                continue
            raw = bytes.fromhex(parts[1])
            counter = raw[0]
            record = list(raw[1:77])
            entries.append((counter, record))
    return entries


def fmt(rec, offset, size):
    return "".join("%02x" % rec[offset + j] for j in range(size))


def main():
    ref_path, watch_path, first_frame, steps_limit, field_names = parse_args(sys.argv)

    ref = load_ref(ref_path)
    watch = load_watch(watch_path)

    if field_names is not None:
        order = {name: idx for idx, (name, _, _) in enumerate(FIELDS)}
        compare_fields = sorted((FIELD_MAP[n] for n in field_names),
                                key=lambda f: order[f[0]])
    else:
        compare_fields = FIELDS

    # Walk WATCH lines, deriving step numbers from the u8 counter.
    steps = []          # list of (k, record)
    skipped = []        # step numbers missing from WATCH
    if watch:
        k = 0
        prev = watch[0][0]
        for counter, record in watch[1:]:
            delta = (counter - prev) & 0xFF
            if delta:
                if delta > 1:
                    for sk in range(k + 1, k + delta):
                        skipped.append(sk)
                k += delta
                steps.append((k, record))
                prev = counter

    total_found = len(steps)
    if steps_limit is not None:
        compare = [s for s in steps if s[0] <= steps_limit]
    else:
        compare = list(steps)
    compare.sort(key=lambda s: s[0])

    out = []
    matched = 0
    compared = 0
    first_mismatch = None
    missing = False
    exit_code = 0

    if compare:
        last_k = compare[-1][0]
    else:
        last_k = 0

    step_map = {k: rec for k, rec in compare}

    for sk in range(1, last_k + 1):
        frame = first_frame + 2 * sk

        if sk in skipped:
            out.append("step %d: skipped" % sk)
            missing = True
            exit_code = 1
            if first_mismatch is None:
                first_mismatch = (sk, frame)
            continue

        if sk not in step_map:
            # --steps N asked for more steps than WATCH contains.
            continue

        if frame not in ref:
            out.append("step %d frame %d: frame %d not in REF, stopping" % (sk, frame, frame))
            missing = True
            exit_code = 1
            if first_mismatch is None:
                first_mismatch = (sk, frame)
            break

        compared += 1
        port_rec = step_map[sk]
        ref_rec = ref[frame]

        diffs = []
        for name, off, size in compare_fields:
            pv = fmt(port_rec, off, size)
            rv = fmt(ref_rec, off, size)
            if pv != rv:
                diffs.append("%s port=%s ref=%s" % (name, pv, rv))

        if diffs:
            out.append("step %d frame %d: %s" % (sk, frame, ", ".join(diffs)))
            exit_code = 1
            if first_mismatch is None:
                first_mismatch = (sk, frame)
        else:
            matched += 1

    if compared == 0 and exit_code == 0:
        out.append("all 0 steps match")
    elif exit_code == 0:
        out.append("all %d steps match" % compared)
    else:
        sk, frame = first_mismatch
        out.append("matched %d of %d steps; first mismatch at step %d (frame %d)"
                   % (matched, compared, sk, frame))

    if steps_limit is not None and total_found < steps_limit:
        out.append("only %d steps in WATCH" % total_found)
        exit_code = 1

    for line in out:
        print(line)

    sys.exit(exit_code)


if __name__ == "__main__":
    main()
