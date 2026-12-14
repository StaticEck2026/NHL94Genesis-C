/* RULE_PENNAME: long names fit the penalty line (the NHL 94 Genesis ROM's penname mod, mods/penname/penname94.asm).
 *
 * UpdatePA prints the penalized player's "NN First Last" (GetPlayerName) centred on column $11 of the horizontal
 * scoreboard's message line, and ClearPenaltyMessage blanks only the 22 columns 5-26 before each print. A name longer than
 * 22 characters (a roster set's: the cartridge's own never are) ran past the frame, and what it drew outside those columns
 * stayed on screen. With the rule a name that does not fit is shortened as NHL 95 PC's FormatPlayerName does:
 * "NN First Last", else "NN F. Last", else "NN Last", else "NN Last" cut to 22, built in TextBuffer as the
 * ROM's PenNameFit builds it, so the line always lies inside the blanked columns. A name that fits is GetPlayerName's, byte
 * for byte. Off (0) is the cartridge's (native/vanilla/mods.c). */
#include "game.h"
#include "rules.h"
#include "rosters.h"

#define PN_ROOM 22u                                       /* the columns ClearPenaltyMessage blanks */

/* UpdatePA: a1 = mesarea, the penalized player's name, shortened to PN_ROOM characters when it is longer */
MOD_HOOK uint32_t penname_fit(void)
{
    uint32_t a1 = GetPlayerName();
    if (rd16(g.mesarea) <= PN_ROOM + 2u) return a1;       /* fits: the cartridge's line */
    uint16_t p = g.TempPlOffset;
    struct Team *tm = team_struct((int16_t)p < 0);
    const struct RosterPlayer *pl = (const struct RosterPlayer *)(const void *)GetPlayerNamePointer((int16_t)p < 0 ? (uint16_t)(p & 0xFF) : p, tm);
    const uint8_t *s = pl->name.s + 2, *end = pl->name.s + rd16(pl->name.s);
    while (end > s && end[-1] == 0) end--;                /* a 0 pads the String */
    const uint8_t *last = s;
    while (last < end && *last != ' ') last++;
    if (last < end) last++; else last = s;                /* the last name: after the first space, else the whole name */
    unsigned n = (unsigned)(end - last);
    uint8_t *out = ConvertByteToDigits(pl->number, text_buffer());
    *out++ = ' ';
    if (last != s && n <= PN_ROOM - 6u) { *out++ = *s; *out++ = '.'; *out++ = ' '; }   /* "NN F. Last" */
    else if (n > PN_ROOM - 3u) n = PN_ROOM - 3u;                                        /* "NN Last", cut to the room */
    for (unsigned i = 0; i < n; i++) *out++ = last[i];
    return FinalizeTextBuffer(out);
}

/* The goal box too (the ROM's GoalNameScorer / GoalNameAssist). ShowGoalBox's frame is $13 columns from column $B, so 17
 * inside ($C-$1C). Each line is FormatPlayerName's "NN Last" at column $C, then " (n)": the goals (PrintPlayerGoals; a
 * goalie scorer has none, count NULL) or assists (PrintPlayerAssists) of this game, 1 to 3 digits as PrintParenNumber
 * prints them. A last name too long for what is left ran past the frame: "NN Last" is cut to the columns " (n)" leaves,
 * its last one a full stop ("93 Nugent-Ho. (1)").
 * A line that fits is FormatPlayerName's, byte for byte. */
#define GN_ROOM 17
MOD_HOOK uint32_t goalname_fit(uint16_t player, struct Team *tm, const uint8_t *count)
{
    int room = GN_ROOM;
    if (count) {
        int n = (int8_t)count[player];
        room -= 4;                                        /* " (n)" */
        if (n > 9) room--;
        if (n > 99) room--;
    }
    uint32_t a1 = FormatPlayerName(player, tm);
    int len = (int)rd16(g.mesarea) - 2;
    if (len > 0 && text_buffer()[len - 1] == 0) len--;    /* the 0 that pads an odd length */
    if (len <= room) return a1;                           /* fits: the cartridge's line */
    text_buffer()[room - 1] = '.';                        /* the last character kept: a full stop there (the ROM's GoalNameCut) */
    return FinalizeTextBuffer(text_buffer() + room);
}
