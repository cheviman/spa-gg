"""The generator's package for the system this runs on (Windows, Linux or macOS): what a player downloads.

Usage: python tools/make_package.py [--decomp ../spa-decomp] [--out dist] [--name NAME]

With PyInstaller, numpy and Pillow (generator/requirements.txt). The package has the program (a folder with its executable; on macOS
an .app), our tools, spa-decomp's lists of names and places, and README.txt with the licenses. No data of the game: look(folder) stops
the packing when something of it, or a dump, is there. DIST/NAME.zip, or NAME.tar.gz on Linux (it keeps the executable's permission).
"""
import argparse
import ast
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
PROGRAM = "Sonic Pocket Adventure GG Generator"
GENERATOR = ("make_rom.py", "captures.py", "captures.dat", "sound_driver.py", "assemble.py", "program.dat", "layout.json")
# the tools the generator runs (make_rom.py), and with them the ones they import
TOOLS = ("convert", "convert_chaotic_space", "convert_player", "convert_pictures", "convert_sound", "convert_special", "convert_puzzle", "convert_ending",
         "convert_boss_last_utopia", "pack_acts", "convert_boss", "convert_last_utopia_end")
DECOMP = ("tools/forms", "tools/core/asset_formats.py", "tools/extract_assets.py", "symbols.txt", "assets.txt", "asset_names.txt")
ALLOWED = {".py", ".txt", ".json", ".dat", ".png"}


def imports_of(path):
    found = set()
    for node in ast.walk(ast.parse(path.read_text(encoding="utf-8"))):
        if isinstance(node, ast.Import):
            found |= {name.name for name in node.names}
        elif isinstance(node, ast.ImportFrom) and not node.level:
            found |= {node.module, *(f"{node.module}.{name.name}" for name in node.names)}
    return found


def lay(app, decomp):
    """the files as make_rom.py looks for them; the modules of Python's they need"""
    (app / "generator").mkdir(parents=True)
    for name in GENERATOR:
        shutil.copyfile(HERE / "generator" / name, app / "generator" / name)
    left, tools = list(TOOLS), set()
    while left:                                 # our own, from one to the next
        name = left.pop()
        if name in tools or not (HERE / "tools" / f"{name}.py").exists():
            continue
        tools.add(name)
        left += [module.split(".")[0] for module in imports_of(HERE / "tools" / f"{name}.py")]
    (app / "tools" / "frames").mkdir(parents=True)
    for name in tools:
        shutil.copyfile(HERE / "tools" / f"{name}.py", app / "tools" / f"{name}.py")
    for path in (HERE / "tools" / "frames").glob("*.py"):
        shutil.copyfile(path, app / "tools" / "frames" / path.name)
    shutil.copytree(HERE / "assets", app / "assets")
    for name in DECOMP:
        at, to = decomp / name, app / "spa-decomp" / name
        to.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(at, to, ignore=shutil.ignore_patterns("__pycache__")) if at.is_dir() else shutil.copyfile(at, to)
    needed = set().union(*(imports_of(path) for path in app.rglob("*.py")), imports_of(HERE / "generator" / "generator.py"))
    own = {path.stem for path in app.rglob("*.py")} | {"frames", "forms"}
    modules = set()
    for name in needed:
        if name.split(".")[0] in own:
            continue
        try:                                    # (a module, not something out of one)
            __import__(name)
            modules.add(name)
        except ImportError:
            pass
    return sorted(modules)


def look(folder):
    for path in folder.rglob("*"):
        if path.is_file() and (path.suffix not in ALLOWED or path.stat().st_size > 3 << 20):
            sys.exit(f"{path}: this does not go in a package")


def licenses(to):
    """the licenses of what the package carries, out of where it is installed"""
    import importlib.metadata as metadata
    to.mkdir()
    shutil.copyfile(HERE / "LICENSE", to.parent / "LICENSE.txt")
    for name in ("numpy", "pillow", "pyinstaller"):
        found = [file for file in metadata.files(name) or [] if file.name.upper().startswith(("LICENSE", "COPYING")) and "dist-info" in str(file)]
        for n, file in enumerate(found):
            shutil.copyfile(file.locate(), to / f"{name}{'-' + str(n + 1) if n else ''}.txt")
        if not found:
            sys.exit(f"{name}: no license found")
    for folder in (Path(sys.base_prefix), Path(sys.base_prefix) / "lib" / f"python{sys.version_info[0]}.{sys.version_info[1]}"):
        for name in ("LICENSE.txt", "LICENSE"):
            if (folder / name).exists():
                shutil.copyfile(folder / name, to / "python.txt")
                return
    import site  # noqa: F401  (it makes the builtin license)
    (to / "python.txt").write_text("Python " + platform.python_version() + ", Python Software Foundation License Version 2: "
                                   "https://docs.python.org/3/license.html\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--decomp", type=Path, default=HERE.parent / "spa-decomp")
    parser.add_argument("--out", type=Path, default=HERE / "dist")
    parser.add_argument("--work", type=Path, default=HERE / "build" / "package")
    system = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")
    machine = {"AMD64": "x64", "x86_64": "x64", "ARM64": "arm64", "aarch64": "arm64"}.get(platform.machine(), platform.machine())
    parser.add_argument("--name", default=f"spa-gg-generator-{system}-{machine}")
    args = parser.parse_args()
    work = args.work / args.name
    if work.exists():
        shutil.rmtree(work)
    app = work / "app"
    modules = lay(app, args.decomp)
    look(app)
    icons = HERE / "generator" / "icon"
    icon = icons / ("icon.icns" if system == "macos" else "icon.ico")
    separator = ";" if system == "windows" else ":"
    command = [sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean", "--onedir", "--windowed", "--name", PROGRAM, "--icon", icon,
               "--add-data", f"{app}{separator}app", "--python-option", "hash_seed=0", "--distpath", work / "dist", "--workpath", work / "work",
               "--specpath", work, "--log-level", "WARN", *(part for module in modules for part in ("--hidden-import", module)),
               *(["--osx-bundle-identifier", "com.chevimanports.spagg.generator"] if system == "macos" else []), HERE / "generator" / "generator.py"]
    environment = dict(os.environ)
    if system == "linux":                       # Python's own libtcl and libtk: without this PyInstaller takes the system's, of another version
        environment["LD_LIBRARY_PATH"] = str(Path(sys.base_prefix) / "lib")
    subprocess.run([str(part) for part in command], check=True, env=environment)
    package = work / args.name
    if system == "macos":
        package.mkdir()
        shutil.copytree(work / "dist" / f"{PROGRAM}.app", package / f"{PROGRAM}.app", symlinks=True)
        bundle = package / f"{PROGRAM}.app"
        subprocess.run(["codesign", "--force", "--deep", "--sign", "-", bundle], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", bundle], check=True)
    else:
        shutil.copytree(work / "dist" / PROGRAM, package, symlinks=True)
    shutil.copyfile(HERE / "generator" / "README.txt", package / "README.txt")
    licenses(package / "licenses")
    args.out.mkdir(parents=True, exist_ok=True)
    if system == "linux":
        made = args.out / f"{args.name}.tar.gz"
        with tarfile.open(made, "w:gz") as held:
            held.add(package, args.name)
    elif system == "macos":
        made = args.out / f"{args.name}.zip"
        subprocess.run(["ditto", "-c", "-k", "--keepParent", package, made], check=True)
    else:
        made = args.out / f"{args.name}.zip"
        with zipfile.ZipFile(made, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as held:
            for path in sorted(package.rglob("*")):
                if path.is_file():
                    held.write(path, Path(args.name) / path.relative_to(package))
    print(f"{made}: {made.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
