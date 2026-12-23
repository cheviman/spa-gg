"""The Game Gear ROM of Sonic Pocket Adventure, from the player's own cartridge dump.

make(dump, rom, tell) works in a temporary folder: it cuts the cartridge's files (spa-decomp's extract_assets.py), draws the screens the
converters start from (captures.py), plays the sounds (sound_driver.py), runs this repository's converters (tools/) as tools/build.py does,
and puts what they make with the port's program (assemble.py, program.dat). The result is always the same ROM: its hash is checked.

layout.json (tools/make_package.py) has the numbers of the build program.dat comes from: each tool's first bank, the banks' lengths, the
acts, the starts, the ROM's hash.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
DUMP_SIZE = 0x200000
SOUND_PARTS = 4
DUMP_CRC = 0x8BD22145                           # the World release, its save area erased (356F0849 is the same with a first save in it)
SAVE_AREA = slice(0x1F8000, 0x1FC000)
QUIET = {"creationflags": subprocess.CREATE_NO_WINDOW} if sys.platform == "win32" else {}


class Failed(Exception):
    """what the player is told"""


def read_dump(path):
    """the cartridge's bytes, out of a file or of a .zip with it"""
    path = Path(path)
    try:
        data = path.read_bytes()
        if data[:4] == b"PK\x03\x04":
            import io
            import zipfile
            with zipfile.ZipFile(io.BytesIO(data)) as held:
                inside = [entry for entry in held.infolist() if entry.file_size == DUMP_SIZE]
                data = held.read(inside[0]) if inside else b""
    except Exception as error:                  # (a .zip has many ways to be wrong)
        raise Failed(f"{path.name} cannot be read: {error}") from None
    if len(data) == DUMP_SIZE:                  # (the player's own saves are no part of the game)
        data = bytearray(data)
        data[SAVE_AREA] = b"\xFF" * (SAVE_AREA.stop - SAVE_AREA.start)
        data = bytes(data)
    if len(data) != DUMP_SIZE or zlib.crc32(data) != DUMP_CRC:
        raise Failed(f"{path.name} is not the game this needs: Sonic the Hedgehog Pocket Adventure (World) for the Neo Geo Pocket Color, "
                     "a file of 2,097,152 bytes.")
    return data


class Work:
    """the temporary folder: spa-decomp and spa-gg one beside the other, as the tools look for them (tools/places.py)"""

    def __init__(self, folder, workers):
        self.folder, self.workers = Path(folder), workers
        self.decomp, self.port = self.folder / "spa-decomp", self.folder / "spa-gg"
        self.tools, self.build, self.gen = self.port / "tools", self.port / "build", self.port / "gen"
        self.running, self.lock, self.stopped = set(), threading.Lock(), False
        self.times = {}

    def tool(self, script, *arguments, cwd=None):
        """a tool in a process of its own; the packed program runs a .py it is given (generator.py)"""
        began = time.time()
        environment = dict(os.environ, PYTHONIOENCODING="utf-8", PYTHONUTF8="1", PYTHONHASHSEED="0", OPENBLAS_NUM_THREADS="1")
        with self.lock:
            if self.stopped:
                raise Failed("Stopped.")
            process = subprocess.Popen([sys.executable, str(script), *map(str, arguments)], cwd=cwd or self.port, env=environment,
                                       stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **QUIET)
            self.running.add(process)
        out = process.communicate()[0].decode("utf-8", "replace")
        with self.lock:
            self.running.discard(process)
        self.times[f"{Path(script).stem} {' '.join(map(str, arguments))[:24]}"] = time.time() - began
        if self.stopped:
            raise Failed("Stopped.")
        if process.returncode:
            raise Failed(f"{Path(script).name} failed ({process.returncode}):\n{out[-3000:]}")
        return out

    def stop(self):
        with self.lock:
            self.stopped = True
            for process in self.running:
                process.kill()


def starts(work, layout):
    """spa's RAM as each act starts, the bytes tools/pack_acts.py reads (its start_of); the rest is 0"""
    files = []
    for act in layout["acts"]:
        ram = bytearray(0x3000)
        for at, data in layout["starts"][act].items():
            data = bytes.fromhex(data)
            ram[int(at, 16):int(at, 16) + len(data)] = data
        files.append(work.build / "starts" / f"{act}.bin")
        files[-1].write_bytes(ram)
    return files


def convert(work, dump, layout, tell):
    import captures
    gen, tools, build, first = work.gen, work.tools, work.build, layout["first_banks"]
    pictures, ending, sound, levels = (build / name for name in ("pictures", "ending", "sound", "levels"))
    for folder in (pictures, ending, sound, levels, build / "starts", gen):
        folder.mkdir(parents=True, exist_ok=True)
    rom = work.decomp / "rom" / "sonic.ngc"
    rom.parent.mkdir(exist_ok=True)
    rom.write_bytes(dump)
    acts = [levels / act for act in layout["acts"]]
    began, done, steps = time.time(), [0], 14 + SOUND_PARTS + len(layout["acts"])

    def step(name, call, *arguments):
        call(*arguments)
        with work.lock:
            done[0] += 1
            work.times.setdefault(name, time.time() - began)
            tell(done[0] / steps, name)

    # what is still to come, by name; each waits for the ones it reads
    room = threading.Semaphore(work.workers)
    ready = {}

    def after(names, name, call, *arguments):
        def go():
            for other in names:
                ready[other].result()
            with room:
                step(name, call, *arguments)
        ready[name] = waiting.submit(go)
    waiting = ThreadPoolExecutor(steps + 4)
    tool = lambda script, *arguments: (lambda: work.tool(tools / script, *arguments))
    out = ("--out", gen)
    after([], "the cartridge's files", lambda: work.tool(work.decomp / "tools" / "extract_assets.py", cwd=work.decomp))
    after([], "the screens", captures.make, dump, pictures, ending)
    for part in range(SOUND_PARTS):
        after([], f"the sounds, {part + 1}", lambda part=part: work.tool(HERE / "sound_driver.py", rom, sound, part, SOUND_PARTS))
    files, screens = ["the cartridge's files"], ["the cartridge's files", "the screens"]
    for act in sorted(layout["acts"], key=lambda act: -layout["level_times"].get(act, 0)):
        if act != "chaotic_space":              # (spa has no level there: a tool of its own)
            level = act[:-5] + "/" + act[-4:] if act[-5:-1] == "_act" else act
            after(files, f"level: {act}", tool("convert.py", "--out", levels, level))
    after(files, "level: chaotic_space", tool("convert_chaotic_space.py"))
    every = [f"level: {act}" for act in layout["acts"]]
    after(files, "Sonic", tool("convert_player.py", *out, "--first-bank", first["player"]))
    after(files, "Tails", tool("convert_player.py", "--character", 1, *out, "--first-bank", first["tails"]))
    after(screens, "the title and the menus", tool("convert_pictures.py", *layout["acts"], *out, "--first-bank", first["pictures"]))
    after([f"the sounds, {part + 1}" for part in range(SOUND_PARTS)], "the music", tool("convert_sound.py", sound, gen, "--rom", rom, "--first-bank", first["sound"]))
    after(screens, "the special stages", tool("convert_special.py", gen, "--first-bank", first["special"]))
    after(screens, "the puzzle", tool("convert_puzzle.py", *out, "--first-bank", first["puzzle"]))
    after(screens, "the endings", tool("convert_ending.py", "--out", gen, "--first-bank", first["ending"]))
    after(["level: last_utopia"], "the last boss", tool("convert_boss_last_utopia.py", levels / "last_utopia", *out, "--bank", first["text"] + 1))
    after(every, "the levels' banks", lambda: work.tool(
        tools / "pack_acts.py", *acts, "--dumps", *starts(work, layout), *out, "--first-bank", first["acts"], "--room-after", layout["boss_act"],
        "--text-bank", first["text"], "--frames-first", first["frames"], "--holes", json.dumps(layout["holes"])))
    after(["the levels' banks"], "the first boss", tool("convert_boss.py", levels / layout["boss_act"], "--palettes", gen / layout["boss_act"],
                                                      *out, "--bank", first["boss"]))
    after(["the levels' banks"], "the last boss's end", tool("convert_last_utopia_end.py", levels / "last_utopia", *out))
    failed = None
    for name in ready:
        try:
            ready[name].result()
        except Exception as error:              # (the first one is the one told: the others are stopped by it)
            failed = failed or error
            work.stop()
    waiting.shutdown()
    if failed:
        raise failed
    # the objects' frames that go at the end of the raw banks, as tools/build.py puts them (assemble.py puts the C ones')
    for bank, (_, data) in json.loads((gen / "fills.json").read_text()).items():
        for path in gen.glob(f"*_bank{bank}.bin"):
            path.write_bytes(path.read_bytes() + bytes.fromhex(data))


def set_up(work):
    """the tools, copied to the temporary folder"""
    source = HERE.parent
    if (source / "spa-decomp" / "tools").is_dir():          # the package's: tools/make_package.py
        shutil.copytree(source / "spa-decomp", work.decomp)
    else:                                       # the repositories, one beside the other
        for name in ("tools/forms", "tools/core/asset_formats.py", "tools/extract_assets.py", "symbols.txt", "assets.txt", "asset_names.txt"):
            at, to = source.parent / "spa-decomp" / name, work.decomp / name
            to.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(at, to, ignore=shutil.ignore_patterns("__pycache__")) if at.is_dir() else shutil.copyfile(at, to)
    for name in ("tools", "assets"):
        shutil.copytree(source / name, work.port / name, ignore=shutil.ignore_patterns("__pycache__", "host"))


def make(dump, tell=lambda part, name: None, workers=None, keep=None, stopper=None):
    """the ROM's bytes. tell(part done, step's name) as it goes; keep: a folder to work in that stays; stopper: is given how to stop it"""
    import assemble
    layout = json.loads((HERE / "layout.json").read_text(encoding="utf-8"))
    workers = workers or max(1, min(os.cpu_count() or 1, 16))
    temporary = None if keep else tempfile.TemporaryDirectory(prefix="spa-gg-", ignore_cleanup_errors=True)
    try:
        work = Work(keep or temporary.name, workers)
        if stopper:
            stopper(work.stop)
        set_up(work)
        convert(work, dump, layout, tell)
        make.times = work.times
        rom = assemble.assemble(work.gen, (HERE / "program.dat").read_bytes())
        if hashlib.sha256(rom).hexdigest() != layout["sha256"]:
            raise Failed("The ROM came out different from the one that was tested. Please report it, with your system's name.")
        return rom
    finally:
        if temporary:
            temporary.cleanup()
