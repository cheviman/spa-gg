"""
pack.py -- Pack a converted act into C source files for SDCC in 16 KB ROM banks.

Reads tiles.bin, blocks.bin, map.bin, palette.bin and info.json from ACT_FOLDER
and writes bankN.c files, level_palette.c and level_data.h into OUT.

Layout:
  Three areas start on successive banks from --first-bank:
    Tiles:  512 tiles per bank (32 bytes each).  Tile i lives in
            TILES_BANK + i // 512 at offset (i % 512) * 32.
    Blocks: 512 blocks per bank (32 bytes each). Block i lives in
            BLOCKS_BANK + i // 512 at offset (i % 512) * 32.
    Map:    Each row is width * 2 bytes.  ROWS_PER_BANK = 16384 // (width * 2).
            Row r lives in MAP_BANK + r // ROWS_PER_BANK at offset
            (r % ROWS_PER_BANK) * width * 2.
    Rings:  one bank after the map: ring_columns (a number for each block
            column and one more: where its rings start), ring_places (row of
            16 pixels * 2 + the right half) and ring_gone (each ring tile's
            entry once the ring is taken), as convert.py wrote them.
  Each bank's data is packed from offset 0 with no padding at the end.
  Bank 255 must never be used.
"""

import sys
import os
import json
import argparse


def main():
    parser = argparse.ArgumentParser(description="Pack a converted act into C bank files.")
    parser.add_argument("act_folder", help="Folder containing tiles.bin, blocks.bin, map.bin, palette.bin, info.json")
    parser.add_argument("--out", required=True, help="Output directory for C files")
    parser.add_argument("--first-bank", type=int, default=2, help="First ROM bank number (default 2)")
    args = parser.parse_args()

    act_folder = args.act_folder
    out_dir = args.out
    first_bank = args.first_bank

    # Read info.json
    with open(os.path.join(act_folder, "info.json"), "r") as f:
        info = json.load(f)

    blocks_wide = info["blocks wide"]
    size = info["size"]
    total_tiles = info["tiles"]
    total_blocks = info["blocks"]

    width_px = size[0]
    height_px = size[1]

    height_blocks = height_px // 32

    # Read binary files
    with open(os.path.join(act_folder, "tiles.bin"), "rb") as f:
        tiles_data = f.read()
    with open(os.path.join(act_folder, "blocks.bin"), "rb") as f:
        blocks_data = f.read()
    with open(os.path.join(act_folder, "map.bin"), "rb") as f:
        map_data = f.read()
    with open(os.path.join(act_folder, "palette.bin"), "rb") as f:
        palette_data = f.read()

    assert len(palette_data) == 64, "palette.bin must be 64 bytes"

    # the entries 9-15 of line 1 (the sprites' line) that the level's cells use: the sprites' colours it shares
    # (convert.py's "line 1 shared", at the first entry of that colour); screen.c keeps them for the level instead
    # of giving them to the sprites' palettes (bit e - 8, as its entries_taken)
    line1 = [palette_data[32 + i * 2] | palette_data[33 + i * 2] << 8 for i in range(16)]
    kept_entries = 0
    for colour in info.get("line 1 shared", []):
        entry = line1.index(int(colour, 16), 1)
        if entry >= 9:
            kept_entries |= 1 << (entry - 8)

    # Calculate bank assignments
    tiles_bank_start = first_bank
    tiles_banks_needed = (total_tiles + 511) // 512

    blocks_bank_start = tiles_bank_start + tiles_banks_needed
    blocks_banks_needed = (total_blocks + 511) // 512

    ring_tiles = info["ring tiles"]
    per_block_bank, block_bytes = 512, 32

    row_bytes = blocks_wide * 2
    rows_per_bank = 16384 // row_bytes
    total_rows = height_blocks

    map_bank_start = blocks_bank_start + blocks_banks_needed
    map_banks_needed = (total_rows + rows_per_bank - 1) // rows_per_bank

    rings_bank = map_bank_start + map_banks_needed
    last_bank = rings_bank
    rings = info["rings"]
    with open(os.path.join(act_folder, "rings.bin"), "rb") as f:
        rings_data = f.read()
    with open(os.path.join(act_folder, "ring_gone.bin"), "rb") as f:
        gone_data = f.read()
    assert len(rings_data) == (blocks_wide + 1) * 2 + rings and len(gone_data) == ring_tiles * 2
    starts = [rings_data[i] | rings_data[i + 1] << 8 for i in range(0, blocks_wide * 2 + 2, 2)]
    places = rings_data[blocks_wide * 2 + 2:]
    if last_bank >= 255:
        print(f"ERROR: last bank {last_bank} would use or exceed bank 255", file=sys.stderr)
        sys.exit(1)

    # Build bank data: dict bank_number -> bytes
    bank_data = {}

    # Tiles
    for i in range(total_tiles):
        bank_num = tiles_bank_start + i // 512
        offset = (i % 512) * 32
        chunk = tiles_data[i * 32:(i + 1) * 32]
        if bank_num not in bank_data:
            bank_data[bank_num] = bytearray()
        # Ensure the bytearray is large enough
        needed = offset + 32
        while len(bank_data[bank_num]) < needed:
            bank_data[bank_num].extend(b'\x00')
        bank_data[bank_num][offset:offset + 32] = chunk

    # Blocks
    for i in range(total_blocks):
        bank_num = blocks_bank_start + i // per_block_bank
        offset = (i % per_block_bank) * block_bytes
        chunk = blocks_data[i * block_bytes:(i + 1) * block_bytes]
        if bank_num not in bank_data:
            bank_data[bank_num] = bytearray()
        needed = offset + block_bytes
        while len(bank_data[bank_num]) < needed:
            bank_data[bank_num].extend(b'\x00')
        bank_data[bank_num][offset:offset + block_bytes] = chunk

    # Map rows
    for r in range(total_rows):
        bank_num = map_bank_start + r // rows_per_bank
        offset = (r % rows_per_bank) * row_bytes
        chunk = map_data[r * row_bytes:(r + 1) * row_bytes]
        if bank_num not in bank_data:
            bank_data[bank_num] = bytearray()
        needed = offset + row_bytes
        while len(bank_data[bank_num]) < needed:
            bank_data[bank_num].extend(b'\x00')
        bank_data[bank_num][offset:offset + row_bytes] = chunk

    # Trim each bank to actual used length (no trailing zeros beyond last written byte)
    # We need to find the true high-water mark per bank
    # Rebuild from scratch tracking max offset written
    bank_max = {}
    for i in range(total_tiles):
        bank_num = tiles_bank_start + i // 512
        end = (i % 512) * 32 + 32
        bank_max[bank_num] = max(bank_max.get(bank_num, 0), end)

    for i in range(total_blocks):
        bank_num = blocks_bank_start + i // per_block_bank
        end = (i % per_block_bank + 1) * block_bytes
        bank_max[bank_num] = max(bank_max.get(bank_num, 0), end)

    for r in range(total_rows):
        bank_num = map_bank_start + r // rows_per_bank
        end = (r % rows_per_bank) * row_bytes + row_bytes
        bank_max[bank_num] = max(bank_max.get(bank_num, 0), end)

    # Trim banks
    for bank_num in bank_data:
        bank_data[bank_num] = bank_data[bank_num][:bank_max[bank_num]]

    # Create output directory
    os.makedirs(out_dir, exist_ok=True)

    # Write bankN.c files
    total_bytes = 0
    bank_numbers = sorted(bank_data.keys())

    for bank_num in bank_numbers:
        data = bank_data[bank_num]
        total_bytes += len(data)
        filename = os.path.join(out_dir, f"bank{bank_num}.c")
        with open(filename, "w", newline="\n") as f:
            f.write(f"/* Bank {bank_num} */\n")
            f.write(f"const unsigned char level_bank{bank_num}[] = {{\n")
            for i, b in enumerate(data):
                if i > 0:
                    f.write(", ")
                if i % 16 == 0:
                    f.write("\n    ")
                f.write(f"0x{b:02X}")
            f.write("\n};\n")

    def table(data):
        return ",\n".join("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 24]) for i in range(0, len(data), 24))

    # (an array of no bytes is not C: an act without rings gets one of 0)
    with open(os.path.join(out_dir, f"bank{rings_bank}.c"), "w", newline="\n") as f:
        f.write(f"/* Bank {rings_bank}: the act's rings */\n")
        if rings > 255:
            raise SystemExit(f"{rings} rings, more than a byte counts")
        f.write(f"const unsigned char ring_columns[] = {{\n    {', '.join(map(str, starts))}\n}};\n")
        f.write(f"const unsigned char ring_places[] = {{\n{table(places or bytes(1))}\n}};\n")
        f.write("const unsigned int ring_gone[] = {\n    " + ", ".join(
            f"0x{gone_data[i] | gone_data[i + 1] << 8:04X}" for i in range(0, len(gone_data), 2)) + "\n};\n"
            if gone_data else "const unsigned int ring_gone[] = { 0 };\n")
    bank_numbers.append(rings_bank)
    total_bytes += len(rings_data) + len(gone_data)

    # Write level_palette.c
    with open(os.path.join(out_dir, "level_palette.c"), "w", newline="\n") as f:
        f.write('#include "level_data.h"\n')
        f.write("const unsigned char level_palette[64] = {\n")
        for i, b in enumerate(palette_data):
            if i > 0:
                f.write(", ")
            if i % 16 == 0:
                f.write("    ")
            f.write(f"0x{b:02X}")
        f.write("\n};\n")
        f.write(f"const unsigned char level_kept_entries = 0x{kept_entries:02X};\n")

    # Write level_data.h
    with open(os.path.join(out_dir, "level_data.h"), "w", newline="\n") as f:
        f.write("#ifndef LEVEL_DATA_H\n")
        f.write("#define LEVEL_DATA_H\n")
        f.write(f"#define LEVEL_WIDTH {blocks_wide}\n")
        f.write(f"#define LEVEL_HEIGHT {height_blocks}\n")
        f.write(f"#define LEVEL_TILES {total_tiles - ring_tiles * 3}\n")
        f.write(f"#define LEVEL_RINGS {rings}\n")
        f.write(f"#define LEVEL_RING_TILES {ring_tiles}   /* the last of LEVEL_TILES; their 3 other frames after */\n")
        f.write(f"#define LEVEL_RINGS_BANK {rings_bank}\n")
        f.write(f"#define LEVEL_BLOCKS {total_blocks}\n")
        f.write(f"#define LEVEL_TILES_BANK {tiles_bank_start}\n")
        f.write(f"#define LEVEL_BLOCKS_BANK {blocks_bank_start}\n")
        f.write(f"#define LEVEL_MAP_BANK {map_bank_start}\n")
        f.write(f"#define LEVEL_MAP_ROWS_PER_BANK {rows_per_bank}\n")
        f.write(f"#define LEVEL_LAST_BANK {last_bank}\n")
        f.write("extern const unsigned char level_palette[64];\n")
        f.write("extern const unsigned char level_kept_entries;   /* line 1's entries 9-15 the level uses (bit e - 8) */\n")
        f.write("extern const unsigned char ring_columns[];\n")
        f.write("extern const unsigned char ring_places[];   /* in LEVEL_RINGS_BANK */\n")
        f.write("extern const unsigned int ring_gone[];\n")
        f.write("#endif\n")

    # Print summary
    act_name = os.path.basename(os.path.normpath(act_folder))
    bank_list = ", ".join(str(b) for b in bank_numbers)
    print(f"{act_name}: banks [{bank_list}], {total_bytes} bytes")


if __name__ == "__main__":
    main()
