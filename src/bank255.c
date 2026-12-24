/* The ROM's last bank (255), so that makesms writes 4 MB: the standard Sega mapper's 256 banks of 16 KB. Nothing reads it: the EverDrive
   GG X7's own system is in the last 8 banks (248 to 255), so the game's end at the 247th (tools/build.py's LAST_BANK). */
const unsigned char last_bank_mark[] = "spa-gg: bank 255 of 256";
