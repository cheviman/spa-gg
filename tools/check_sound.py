"""check_sound.py - What the PSG was sent in a run (tools/ggrun.mjs --psg FILE), frame by frame, against a sound's frames
(tools/convert_sound.py's frames_of, from what spa's driver wrote): the registers of the channels that are heard.
  py tools/check_sound.py PSG_FILE CAPTURE.json [--from FRAME] [--frames N]   (--from: look for its start from there on)
"""
import argparse
import json
from pathlib import Path

from convert_sound import frames_of


def played(path):
    state, last, out = [0, 0, 0, 0, 15, 15, 15, 15], 0, {}
    for line in Path(path).read_text().splitlines():
        frame, *values = line.split()
        for value in values:
            if value[0] == "s":
                continue
            v = int(value, 16)
            if v & 0x80:
                last = v >> 4 & 7
            c = last >> 1
            if last & 1:
                state[4 + c] = v & 15
            elif c == 3:
                state[3] = v & 7
            else:
                state[c] = state[c] & 0x3F0 | v & 15 if v & 0x80 else state[c] & 15 | (v & 0x3F) << 4
        out[int(frame)] = tuple(state)
    return out


def heard(s, channels):
    return tuple((s[c], s[4 + c]) if s[4 + c] < 15 else None for c in channels)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("psg"), parser.add_argument("capture", type=Path)
    parser.add_argument("--from", dest="first", type=int, default=0), parser.add_argument("--frames", type=int, default=10 ** 6)
    args = parser.parse_args()
    changes = played(args.psg)
    end = max(changes)
    states, now = [], (0, 0, 0, 0, 15, 15, 15, 15)
    for frame in range(end + 1):
        now = changes.get(frame, now)
        states.append(now)
    frames, loop = frames_of(json.loads(args.capture.read_text()))
    if loop >= 0:                               # the loop again, as long as the run goes on
        frames = frames + frames[loop:] * (len(states) // max(1, len(frames) - loop) + 1)
    channels = [c for c in range(4) if any(f[4 + c] < 15 for f in frames)]
    wanted = [heard(f, channels) for f in frames[:args.frames]]
    had = [heard(s, channels) for s in states]
    best = max(range(args.first, min(args.first + 400, len(had))),
               key=lambda at: sum(a == b for a, b in zip(had[at:at + 200], wanted)))
    pairs = list(zip(had[best:], wanted))
    same = sum(a == b for a, b in pairs)
    print(f"{args.capture.stem}: from frame {best}, {same} of {len(pairs)} frames the same")
    for at, (a, b) in enumerate(pairs):
        if a != b:
            print("  the first other:", best + at, "sent", a, "wanted", b)
            break


if __name__ == "__main__":
    main()
