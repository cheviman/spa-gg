"""Turn reference RAM write logs into one snapshot per frame."""

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]


def parse_args(argv):
    """Parse command-line arguments by hand.

    Usage: LOG FIRST LAST [--log LOG FIRST LAST ...] --frames A B -o OUT
    """
    if len(argv) < 4:
        print(f"Usage: {Path(argv[0]).name} LOG FIRST LAST "
              "[--log LOG FIRST LAST ...] --frames A B -o OUT")
        sys.exit(1)

    logs = []
    logs.append((argv[1], int(argv[2], 16), int(argv[3], 16)))

    i = 4
    frames_a = frames_b = None
    out_path = None

    while i < len(argv):
        if argv[i] == "--log":
            if i + 3 >= len(argv):
                print("Error: --log requires LOG FIRST LAST")
                sys.exit(1)
            logs.append((argv[i + 1], int(argv[i + 2], 16), int(argv[i + 3], 16)))
            i += 4
        elif argv[i] == "--frames":
            if i + 2 >= len(argv):
                print("Error: --frames requires A B")
                sys.exit(1)
            frames_a = int(argv[i + 1])
            frames_b = int(argv[i + 2])
            i += 3
        elif argv[i] == "-o":
            if i + 1 >= len(argv):
                print("Error: -o requires OUT")
                sys.exit(1)
            out_path = argv[i + 1]
            i += 2
        else:
            print(f"Error: unknown argument {argv[i]!r}")
            sys.exit(1)

    if frames_a is None or frames_b is None:
        print("Error: --frames is required")
        sys.exit(1)
    if out_path is None:
        print("Error: -o is required")
        sys.exit(1)

    return logs, frames_a, frames_b, out_path


def load_writes(path, first, last):
    """Read a log file and return a list of (frame, address, value).

    Only lines whose third field is 'W' are kept.  Addresses outside
    [first, last] are silently dropped.
    """
    writes = []
    text = Path(path).read_text(encoding="utf-8")
    for line in text.splitlines():
        parts = line.split()
        if len(parts) != 5:
            continue
        if parts[2] != "W":
            continue
        frame = int(parts[0])
        addr = int(parts[3], 16)
        val = int(parts[4], 16)
        if first <= addr <= last:
            writes.append((frame, addr, val))
    return writes


def snapshots(logs, a, b):
    """Return a list of (frame, [bytes, ...]) for frames *a* through *b*.

    *logs* is a list of (path, first, last) tuples.  Each element of the
    inner list is a bytearray of length (last - first + 1) representing
    the memory range for that log at the given frame.
    """
    # Pre-load writes per log, grouped by frame.
    all_writes = []
    sizes = []
    for path, first, last in logs:
        writes = load_writes(path, first, last)
        all_writes.append(writes)
        sizes.append(last - first + 1)

    # Build a sorted list of (frame, log_index, addr, val) across all logs.
    events = []
    for li, writes in enumerate(all_writes):
        for frame, addr, val in writes:
            events.append((frame, li, addr, val))
    events.sort(key=lambda e: e[0])

    # Memory state: start at 0 for every byte.
    mem = [bytearray(s) for s in sizes]
    ei = 0  # event index

    result = []
    for frame in range(a, b + 1):
        # Apply all events with frame <= current frame.
        while ei < len(events) and events[ei][0] <= frame:
            _, li, addr, val = events[ei]
            offset = addr - logs[li][1]
            mem[li][offset] = val
            ei += 1
        result.append((frame, [bytes(m) for m in mem]))

    return result


def format_snapshot(frame, mem_list):
    """Format one snapshot line: frame number then hex strings joined by space."""
    parts = [str(frame)]
    for m in mem_list:
        parts.append("".join(f"{b:02X}" for b in m))
    return " ".join(parts)


def main():
    logs, frames_a, frames_b, out_path = parse_args(sys.argv)
    snaps = snapshots(logs, frames_a, frames_b)
    lines = [format_snapshot(frame, mem_list) for frame, mem_list in snaps]
    out = Path(out_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
