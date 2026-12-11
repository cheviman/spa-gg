"""Profile an emulator instruction log by function, reporting per-frame instruction counts and the top N functions by execution count."""
import argparse
import re
from bisect import bisect_right


def main():
    parser = argparse.ArgumentParser(
        description="Profile an emulator instruction log by function."
    )
    parser.add_argument("logs", nargs="+", help="Instruction log file(s)")
    parser.add_argument("--top", type=int, default=30, help="Number of top functions to show (default: 30)")
    parser.add_argument("--symbols", default=r"D:/vs-cheviman/spa-decomp/symbols.txt",
                        help="Path to symbols file")
    parser.add_argument("-o", "--output", required=True, help="Output file path")
    args = parser.parse_args()

    # Parse symbols file
    func_addrs = []
    func_names = []
    sym_re = re.compile(r'^([0-9A-F]{6})  func  (\S+)')
    with open(args.symbols, "r", encoding="utf-8") as f:
        for line in f:
            m = sym_re.match(line)
            if m:
                func_addrs.append(int(m.group(1), 16))
                func_names.append(m.group(2))

    # Sort by address (should already be sorted, but ensure)
    if func_addrs:
        combined = sorted(zip(func_addrs, func_names), key=lambda x: x[0])
        func_addrs = [c[0] for c in combined]
        func_names = [c[1] for c in combined]

    # Parse log files
    log_re = re.compile(r'^(\d+) ([0-9A-F]{6})  ')
    total_instructions = 0
    frame_counts = {}  # frame_num -> count
    func_counts = {}   # func_index -> count

    for log_path in args.logs:
        with open(log_path, "r", encoding="utf-8") as f:
            for line in f:
                m = log_re.match(line)
                if not m:
                    continue
                frame_num = int(m.group(1))
                pc = int(m.group(2), 16)
                total_instructions += 1

                # Count per frame
                frame_counts[frame_num] = frame_counts.get(frame_num, 0) + 1

                # Find function: greatest address <= pc
                idx = bisect_right(func_addrs, pc) - 1
                if idx >= 0:
                    func_counts[idx] = func_counts.get(idx, 0) + 1
                else:
                    # No function found
                    key = -1
                    func_counts[key] = func_counts.get(key, 0) + 1

    # Sort frames in order
    sorted_frames = sorted(frame_counts.keys())

    # Build top N function list
    func_list = []
    for idx, count in func_counts.items():
        if idx >= 0:
            addr = func_addrs[idx]
            name = func_names[idx]
        else:
            addr = None
            name = '?'
        func_list.append((count, addr, name))

    # Sort descending by count, ties by address (unknown sorts last)
    func_list.sort(key=lambda x: (-x[0], x[1] if x[1] is not None else float('inf')))
    top_funcs = func_list[:args.top]

    # Write output
    with open(args.output, "w", encoding="utf-8") as out:
        out.write(f"instructions: {total_instructions} in {len(sorted_frames)} frames\n")
        for frame in sorted_frames:
            out.write(f"frame {frame}: {frame_counts[frame]} instructions\n")
        out.write("\n")
        for count, addr, name in top_funcs:
            if addr is not None:
                addr_str = f"{addr:06X}"
            else:
                addr_str = "------"
            out.write(f"{count:>8} {count / total_instructions:>6.1%} {addr_str} {name}\n")


if __name__ == "__main__":
    main()
