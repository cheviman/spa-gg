"""The generator the players run: it makes Sonic Pocket Adventure's Game Gear ROM out of their own cartridge dump.

    generator                       the window
    generator DUMP                  the window, at work on it at once (a file dropped on the program)
    generator DUMP --out ROM.gg     no window: the ROM, or what went wrong and an exit code
    generator --check               whether the package is whole: each tool starts, and there is what a window needs (no dump is read)

Packed (tools/make_package.py) it is also the Python that runs the converters: given a .py, it runs it (make_rom.py's Work.tool).
"""
import os
import queue
import runpy
import sys
import threading
from pathlib import Path

if getattr(sys, "frozen", False):
    HERE = Path(sys._MEIPASS) / "app" / "generator"
    BESIDE = Path(sys.executable).resolve().parent
    if sys.platform == "darwin" and BESIDE.name == "MacOS":
        BESIDE = BESIDE.parents[2]              # the folder of the .app
else:
    HERE = BESIDE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

ROM_NAME = "Sonic Pocket Adventure (ChevimanPorts).gg"
TITLE = "Sonic Pocket Adventure for the Game Gear"
KINDS = (".ngc", ".ngp", ".npc", ".bin", ".rom", ".zip")
BLUE, DARK, PALE, WHITE = "#1b2fc4", "#0d1666", "#c9d2ff", "#ffffff"


def run_tool():
    """a .py given: run as python would"""
    for name in ("stdout", "stderr"):
        if getattr(sys, name) is None:          # (a window's program has none, unless it is given one)
            setattr(sys, name, open(os.devnull, "w", encoding="utf-8"))
        else:
            getattr(sys, name).reconfigure(encoding="utf-8", errors="replace")
    script = sys.argv[1]
    sys.argv = sys.argv[1:]
    sys.path.insert(0, os.path.dirname(os.path.abspath(script)))
    runpy.run_path(script, run_name="__main__")


def found_beside():
    """the player's dump, when it is beside the program"""
    import make_rom
    try:
        beside = sorted(BESIDE.iterdir())
    except OSError:                             # (macOS may not let it look there)
        return None
    for path in beside:
        if path.suffix.lower() in KINDS and path.is_file() and path.stat().st_size <= 4 << 20:
            try:
                make_rom.read_dump(path)
                return path
            except make_rom.Failed:
                pass
    return None


def in_console(dump, out):
    import make_rom
    try:
        rom = make_rom.make(make_rom.read_dump(dump), lambda part, name: print(f"{part:4.0%}  {name}", flush=True))
        Path(out).write_bytes(rom)
    except (make_rom.Failed, OSError) as error:
        sys.exit(str(error))
    print(f"Done: {out}")


def check():
    """each tool, run as make_rom.py runs it up to its --help: that all it imports is in the package"""
    import subprocess
    import tkinter
    import make_rom
    library = Path(tkinter.Tcl().eval("info library")).resolve()
    if getattr(sys, "frozen", False) and not library.is_relative_to(BESIDE):    # (where it is built the system's own hides that ours fails)
        sys.exit(f"The window's library is not the package's: {library}")
    tools = HERE.parent / "tools"
    scripts = sorted(path for path in tools.glob("*.py") if "argparse" in path.read_text(encoding="utf-8"))
    wrong = 0
    for script in scripts + [HERE.parent / "spa-decomp" / "tools" / "extract_assets.py"]:
        done = subprocess.run([sys.executable, str(script), "--help"], cwd=tools, stdin=subprocess.DEVNULL, capture_output=True, **make_rom.QUIET)
        if done.returncode:
            wrong += 1
            print(f"{script.name}: {done.stderr.decode('utf-8', 'replace')[-1500:]}")
    for name in ("captures.dat", "program.dat", "layout.json", "sound_driver.py"):
        wrong += not (HERE / name).exists()
    if wrong or not scripts:
        sys.exit(f"{wrong} wrong of {len(scripts) + 5}")
    import assemble  # noqa: F401
    import captures  # noqa: F401
    print(f"The package is whole: {len(scripts) + 1} tools start.")


class Window:
    def __init__(self, dump):
        import tkinter as tk
        from tkinter import ttk
        self.tk, self.told, self.stop, self.made = tk, queue.Queue(), None, None
        self.root = root = tk.Tk()
        root.title(TITLE)
        root.configure(bg=WHITE)
        root.resizable(False, False)
        self.picture = tk.PhotoImage(file=str(HERE.parent / "assets" / "generator.png"))
        root.iconphoto(True, tk.PhotoImage(file=str(HERE.parent / "assets" / "generator_icon.png")))
        tk.Label(root, image=self.picture, bg=WHITE, bd=0).pack()
        body = tk.Frame(root, bg=WHITE, padx=28, pady=4)
        body.pack(fill="x")
        tk.Label(body, text=TITLE, bg=WHITE, fg=DARK, font=("TkDefaultFont", 15, "bold")).pack()
        self.text = tk.Label(body, bg=WHITE, fg=DARK, wraplength=440, justify="center", height=4)
        self.text.pack(fill="x", pady=(6, 4))
        style = ttk.Style(root)
        if "clam" in style.theme_names():
            style.theme_use("clam")             # (the systems' own do not take the bar's colours)
        style.configure("Blue.Horizontal.TProgressbar", troughcolor=PALE, background=BLUE, bordercolor=PALE, lightcolor=BLUE, darkcolor=BLUE)
        self.bar = ttk.Progressbar(body, style="Blue.Horizontal.TProgressbar", length=440, maximum=1000)
        self.bar.pack(pady=4)
        style.configure("Blue.TButton", background=BLUE, foreground=WHITE, borderwidth=0, padding=(18, 9), font=("TkDefaultFont", 11, "bold"))
        style.map("Blue.TButton", background=[("active", DARK), ("disabled", PALE)], foreground=[("disabled", WHITE)])
        self.button = ttk.Button(body, style="Blue.TButton", command=self.press)
        self.button.pack(pady=(8, 20))
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.dump = dump or found_beside()
        self.ask()
        if dump:
            self.start()
        root.after(100, self.listen)

    def ask(self):
        self.state = "ask"
        self.bar["value"] = 0
        if self.dump:
            self.text["text"] = f"Found your game: {self.dump.name}\nThe Game Gear ROM will be saved beside it."
            self.button["text"] = "Make the ROM"
        else:
            self.text["text"] = ("Choose your own dump of Sonic the Hedgehog Pocket Adventure (World) for the Neo Geo Pocket Color.\n"
                                 "The Game Gear ROM will be saved beside it.")
            self.button["text"] = "Choose the file..."

    def press(self):
        if self.state == "ask":
            if not self.dump:
                from tkinter import filedialog
                chosen = filedialog.askopenfilename(title="Your Sonic Pocket Adventure dump", filetypes=[
                    ("Neo Geo Pocket Color games", " ".join("*" + kind for kind in KINDS)), ("All files", "*")])
                if not chosen:
                    return
                self.dump = Path(chosen)
            self.start()
        elif self.state == "done":
            self.show_folder()
        elif self.state == "failed":
            self.dump = None
            self.ask()

    def start(self):
        self.state = "work"
        self.button["text"] = "Working..."
        self.button.state(["disabled"])
        self.text["text"] = "Starting..."
        threading.Thread(target=self.work, daemon=True).start()

    def work(self):
        import make_rom

        def stopper(stop):
            self.stop = stop
        try:
            rom = make_rom.make(make_rom.read_dump(self.dump), lambda part, name: self.told.put(("step", part, name)), stopper=stopper)
            self.told.put(("save", rom))
        except make_rom.Failed as error:
            self.told.put(("failed", str(error)))
        except Exception as error:              # (told too: there is no console to see it in)
            self.told.put(("failed", f"{type(error).__name__}: {error}"))

    def listen(self):
        while not self.told.empty():
            kind, *what = self.told.get()
            if kind == "step":
                self.bar["value"] = 1000 * what[0]
                self.text["text"] = f"Making the ROM: it takes a minute or a few.\nReady: {what[1]}"
            elif kind == "save":
                self.save(what[0])
            else:
                self.end("failed", what[0][:600], "Try again")
        self.root.after(100, self.listen)

    def save(self, rom):
        out = self.dump.with_name(ROM_NAME)
        try:
            out.write_bytes(rom)
        except OSError:                         # (a folder one cannot write in)
            from tkinter import filedialog
            chosen = filedialog.asksaveasfilename(title="Save the Game Gear ROM", initialfile=ROM_NAME, defaultextension=".gg")
            if not chosen:
                return self.end("failed", "The ROM was not saved.", "Try again")
            out = Path(chosen)
            try:
                out.write_bytes(rom)
            except OSError as error:
                return self.end("failed", f"The ROM could not be saved: {error}", "Try again")
        self.made = out
        self.bar["value"] = 1000
        self.end("done", f"Done! Your ROM is ready:\n{out.name}\nPlay it in an emulator or on a flash cart that takes 4 MB. Have fun!", "Open its folder")

    def end(self, state, text, button):
        self.state = state
        self.text["text"], self.button["text"] = text, button
        self.button.state(["!disabled"])

    def show_folder(self):
        import subprocess
        folder = str(self.made.parent)
        if sys.platform == "win32":
            os.startfile(folder)
        else:
            subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open", folder])

    def close(self):
        if self.stop:
            self.stop()
        self.root.destroy()


def main():
    if len(sys.argv) > 1 and sys.argv[1].endswith(".py"):
        return run_tool()
    given = [value for value in sys.argv[1:] if not value.startswith("-psn")]       # (macOS's Finder adds one)
    if given == ["--check"]:
        return check()
    if "--out" in given:
        at = given.index("--out")
        if at != 1 or len(given) != 3:
            sys.exit(__doc__)
        return in_console(given[0], given[2])
    try:
        window = Window(Path(given[0]) if given else None)
    except Exception as error:
        if type(error).__name__ not in ("TclError", "ModuleNotFoundError"):
            raise
        sys.exit(f"There is no window here ({error}). In a terminal: generator DUMP --out ROM.gg")
    window.root.mainloop()


if __name__ == "__main__":
    import multiprocessing
    multiprocessing.freeze_support()
    main()
