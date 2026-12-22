"""Where spa-decomp is: the folder beside this one (the generator's working folder has its own, with the assets of the player's cartridge)."""
from pathlib import Path

SPA_DECOMP = Path(__file__).resolve().parents[2] / "spa-decomp"
