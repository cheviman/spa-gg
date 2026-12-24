SONIC POCKET ADVENTURE FOR THE GAME GEAR - ROM GENERATOR
ChevimanPorts

This program makes the Game Gear ROM of Sonic Pocket Adventure from YOUR OWN copy of the original game.
It carries none of the game's graphics, levels or music: they all come from your cartridge's dump.

WHAT YOU NEED
  Your dump of "Sonic the Hedgehog Pocket Adventure (World)" for the Neo Geo Pocket Color:
  a .ngc file of 2,097,152 bytes, or a .zip with it inside.
  No other version works, and please do not ask us for it.

HOW TO USE IT
  1. Unpack everything into a folder.
  2. Open "Sonic Pocket Adventure GG Generator".
  3. Choose your file and press the button. It takes from one to a few minutes.
  4. "Sonic Pocket Adventure (ChevimanPorts).gg" appears beside your file. That is the ROM: play it in a
     Game Gear emulator, or on a flash cart that takes 4 MB ROMs. Carts with a limit of 1 MB (8 Mbit),
     as the original EverDrive GG and the Flash Gear GG Pro, cannot run it.

  Windows: if SmartScreen stops it, choose "More info" and then "Run anyway" (the program is not signed).
  macOS: the first time it will not open, because it is not notarized. Go to System Settings > Privacy & Security,
     and press "Open Anyway". There is a package for Apple silicon (arm64) and another one for Intel (x64).
  Linux: unpack the .tar.gz and run the program. With no window, in a terminal (macOS: the program inside the .app):
     "./Sonic Pocket Adventure GG Generator" YOUR_FILE --out ROM.gg

THE GAME
  Up, down, left, right: move.  1 or 2: jump.  START: pause.
  In OPTIONS you can play as Tails.
  PUZZLE: finish an act to keep the puzzle parts found in it. 1: take or put a part.  2: stock or boards.

THANKS
  This is a fan project, free, with no relation to SEGA or SNK. Sonic the Hedgehog and Sonic Pocket Adventure
  belong to SEGA. The program's code is under the BSD 3-Clause license (LICENSE.txt); it carries Python, NumPy
  and Pillow, and was packed with PyInstaller (the folder licenses).
