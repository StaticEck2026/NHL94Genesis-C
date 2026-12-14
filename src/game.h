/* Shared declarations for the C port. Every routine keeps the asm rebuild's name; the comment
 * on each prototype says which registers carried its arguments and results on the 68k. */
#pragma once
#include <stdint.h>
#include "ram.h"
#include "mem.h"
#include "rom.h"
#include "rules.h"
#include "rosters.h"

/* A byte access to a word flag (btst #n,(x).w) tests bit n of the HIGH byte: bit n+8 of the word. */
#define HI(n) (1u << ((n) + 8))
/* st on a word variable sets its high byte: tst.w then sees a negative value */
#define ST_W(x) ((x) = (uint16_t)(0xFF00 | ((x) & 0xFF)))

/* sort object numbers 0-11 are players (6 home, 6 away) */
#define IS_PLAYER(o) ((o)->SCnum <= 0xB)

/* flag bits, from equals.inc */
enum { sfpz, sfpj, sfspdir, sfssdir, sfwrap, sfscrl, sfslock, sfhor };                 /* sflags (word) */
enum { sf2faceoff, sf2refref, sf2drec, sf2replay, sf2shot, sf2pwrplay, sf2pwrtm, sf2offsig }; /* sflags2 (word) */
enum { sf3llcs, sf3rmplay, sf3alttree, sf3sbut };                                     /* sflags3 (byte) */
enum { gmclock, gmdir, gmpen, gmpendel, gmhl, gmoffs };                                /* gmode (byte) */
enum { dfok, df32c, dfng, dfclock };                                                   /* disflags (word): graphics ready, 32 column mode, no graphics, clock changed */
enum { pfdoff, pfna, pfnc, pfjoycon, pfrev, pfalock, pfteam, pfgoal };                 /* pflags */
enum { pf2fight, pf2aip };                                                             /* pflags2 */
enum { pf3oside, pf3break, pf3gctrl, pf3onetimer, pf3wall, pf3fall };                  /* pflags3 */
enum { MU_FLIPPED = 1, MU_HIGHLIGHT = 2, MU_SERIES_OVER = 4, MU_OT = 0x10, MU_SO = 0x20, MU_NOHL = 0x40, MU_REAL = 0x80 };                       /* struct Matchup flags (gsflags): team1 the tree's bottom team, a highlight to show (gsfhl), the series won (gsfso) */

/* tables94.asm:asstab slot indexes (this ROM's numbers; 92G a* / p* names, 94 extras, anull for slot 0) */
enum {
    anull = 0x00, adefo = 0x01, adefd = 0x02, awingd = 0x03, awingo = 0x04,
    acenterd = 0x05, acentero = 0x06, ascore = 0x07, astanley = 0x08, aeben = 0x09,
    aepen = 0x0A, abench = 0x0B, apenalty = 0x0C, adopen = 0x0D, agoalie = 0x0E,
    agoalietopuck = 0x0F, apuckc = 0x10, anearest = 0x11, ashoot = 0x12, apassrec = 0x13,
    afight = 0x14, afwatch = 0x15, afaceoff = 0x16, afaceoffpl = 0x17, pnorm = 0x18,
    pshad = 0x19, pnothing = 0x1A, pfaceoff = 0x1B, pfaceoff2 = 0x1C, agoaliectrl = 0x1D,
    pshootout = 0x1E, ppenshot = 0x1F, agoaliebreakwait = 0x20, achkpuckc = 0x21,
    abreakaway = 0x22, aonetimer = 0x23
};

/* the work RAM the tests and lockstep compare: every named variable lies below it, the 68k's stack
 * above (the native game's stack is C's). The oracle shim's lockstep hash uses the same bound. */
#define RAM_VARS_END 0xDF00u

/* the home (0) or away team's struct (src/ram.h: struct Team, tmstruct and awtmstruct) */
static inline struct Team *team_struct(int away) { return &g.teams[away ? 1 : 0]; }
/* puckc, who has the puck ($FFxx: nobody): the 68000 keeps it as a word in the puck's own sort
 * object, its newpos and newpnum bytes; st puckc (its high byte $FF): nobody */
static inline uint16_t puck_carrier(void) { const struct SortObj *p = sortobj(puckscnum); return (uint16_t)(p->newpos << 8 | p->newpnum); }
static inline void set_puck_carrier(uint16_t v) { struct SortObj *p = sortobj(puckscnum); p->newpos = (uint8_t)(v >> 8); p->newpnum = (uint8_t)v; }
static inline void puck_loose(void) { sortobj(puckscnum)->newpos = 0xFF; }

/* a 5-word number of the playoff password at a place (passbits, tpassbits): its bytes, with
 * the word below it SuperMult spills into */
static inline uint8_t *pass_bits(rp p) { return ram_bytes(rp_add(p, -2), 12) + 2; }

/* the seed's high word, which the title screens count down with (move.w #$50,seed) */
static inline uint16_t seed_hi(void) { return (uint16_t)(g.seed >> 16); }
static inline void set_seed_hi(uint16_t v) { g.seed = (g.seed & 0xFFFF) | (uint32_t)v << 16; }

/* the message area's text (TextBuffer), after its String's length word */
static inline uint8_t *text_buffer(void) { return g.mesarea + 2; }

/* big-endian reads and writes of host bytes (the cartridge's data, the game's own buffers) */
static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static inline void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static inline void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* palfadenew, the 64 colours the palette fades to: n of them from the cartridge's (big-endian
 * words) at colour c */
static inline void pal_load(unsigned c, const uint8_t *src, unsigned n) { for (unsigned i = 0; i < n; i++) g.palfadenew[c + i] = rd16(src + 2 * i); }
static inline void pal_load_w(unsigned c, const uint16_t *src, unsigned n) { for (unsigned i = 0; i < n; i++) g.palfadenew[c + i] = src[i]; }   /* (colours as words: the roster set's) */
/* team's logo colours where dobitmap's palbits puts a picture's (2: palette 1, 4: palette 2; the
 * cartridge passes TeamLogoPalettes + team x 32 less one or two palettes, so that one is its) */
static inline void logo_colours(uint16_t team, unsigned palbits) { pal_load_w(palbits == 4 ? 0x20 : 0x10, rosters_team(team)->logo_colours, 16); }

/* a 16.16 position as the 68k reads it with move.l (the high word unsigned while it is shifted: a
 * negative's shift is undefined in C) */
#define POS32(o, f) ((int32_t)((uint32_t)(uint16_t)(o) << 16 | (uint16_t)(f)))
/* a sort object from a stored tmsort word (the low word of its RAM address) */
static inline struct SortObj *sortobj_at(uint16_t lo) { return obj_at(ram_at(RAM_BASE + lo)); }

/* divu.w: 32/16 unsigned divide, remainder high / quotient low; unchanged on overflow */
static inline uint32_t m68k_divu(uint32_t dividend, uint16_t divisor)
{
    if (divisor == 0) return dividend;
    uint32_t q = dividend / divisor, r = dividend % divisor;
    if (q > 0xFFFF) return dividend;
    return (r << 16) | q;
}

/* divs.w: 32/16 signed divide. Returns the register value: remainder in the high word, quotient
 * in the low word; on overflow (quotient outside 16 bits) the register is left unchanged. */
static inline int32_t m68k_divs(int32_t dividend, int16_t divisor)
{
    if (divisor == 0) return dividend;
    int32_t q = dividend / divisor, r = dividend % divisor;
    if (q < -32768 || q > 32767) return dividend;
    return (int32_t)(((uint32_t)(uint16_t)r << 16) | (uint16_t)q);
}

/* condition codes returned by routines whose callers test flags (ccr & CCR_N / CCR_Z) */
#define CCR_Z 4
#define CCR_N 8

/* d7 on the 68k: frames since the last game loop pass; set once per frame by DoGameFrame */
extern int16_t elapsed;

/* ---- record field offsets, named as the NHL94Genesis equates ---- */
enum { penmins = 1, penname = 2 };   /* Penaltylist entry: byte delay, byte minutes, then the name String */
enum { dmalen = 4, dmavram = 6 };    /* DMAList entry: source long, length in words, VRAM address */
enum { lipy = 2, lipslots = 4 };     /* LineIconPosTable entry (6 bytes): x, y, slot count - 1 */
enum { tsoff2 = 2, tssize = 4 };     /* TeamStatTextTbl row after its String: two team struct offsets */
enum { pruser = 1, propp = 2, proppuser = 3 };  /* player record (AppendRecordHolder / Vs): the user, opponent team, opponent user */
enum { scoloff2 = 2 };               /* StatColumnOffsets entry: second team struct array offset ($FFFF none) */
enum { hcsum = 1, hcsize = 2 };      /* hot / cold pairs SortHotColdStarters builds in TempBuffer: slot byte, then the sum */

/* ---- main94.asm: power on (src/main.c); sega/SegaInit.asm ---- */
void Start(void);                                       /* power on; does not return */
void SegaInit(void);

/* ---- checksum94.asm: the ROM check ---- */
void ValidationRoutine(void);

/* ---- middle94.asm: shared helpers: palettes, random numbers, joysticks, VRAM ---- */
int n4w_ot_fewer(void);   /* mods/nose4web/overtime: overtime skaters fewer now: RULE_N4W_OT_SKATERS, else RULE_LEAGUE_OT outside the playoffs, 0 none */
uint16_t n4w_ot_target(const struct Team *tm); /* mods/nose4web/overtime: RULE_N4W_OT_SKATERS: team tm's players on the ice in overtime */
uint32_t pen_addr(uint16_t pen);          /* penalty.c: the ROM address of penalty pen's data (Penaltylist's entry) */
uint16_t randomd0(uint16_t range);        /* d0 = range -> d0 = random 0..range-1; advances seed */
uint16_t randomd0s(uint16_t range);       /* d0 -> d0, signed random */
void sfx(int16_t n);                       /* word on stack: sound effect, -1 = none */
void song(int16_t n);                      /* word on stack: song number */
uint16_t Sroot(uint32_t v);                /* d0.l -> d0 */
void forceblack(void);
void forcefade(void);
void CopyPaletteToCRAM(void);
void UnpackNibbles(uint32_t src, uint16_t count);                 /* a0, d0 */
void remap(uint32_t src, uint32_t table, uint16_t words, uint16_t vram);   /* a0, a1, d0, d1 */
void waitx(uint16_t frames, uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3);   /* d0 -> d0-d3 */
uint16_t waitxsr(uint16_t frames);         /* d0 -> d1 */
uint16_t waitjoy(void);                    /* -> d1 */
uint16_t orjoy(void);                      /* -> d1 */
void nodiag(uint16_t *d1, uint16_t d3);
void ProcessInputWithRepeat(uint16_t *d1, uint16_t d2, uint16_t d3);
void ReadJoy(uint8_t pad, uint16_t *d0, uint16_t *d1);           /* d0.b -> d0, d1 */
void DoDMApro(uint32_t src, uint16_t words, uint16_t vram);      /* a0, d0, d1 */
void DoDMA_nd2(uint16_t words, uint16_t dst, uint16_t src);      /* d0, d1, d2 (VRAM to VRAM) */
void WaitDMA(void);
void setVram(uint16_t colour);             /* d0 */
void setVram_0(void);
/* ---- decompress94.asm: graphics decompression ---- */
uint16_t DecompressGraphicsWithRemap(uint32_t tiles, uint16_t start, uint32_t cb);  /* a2, d4, table after the call -> d4 */
uint16_t DecompressGraphics(uint32_t tiles, uint16_t start);     /* a2, d4 -> d4 */
/* DecompressBytecode's registers: a0 = data, d1 = ring buffer index, d3 = VRAM address */
struct Unpack { uint32_t src; uint8_t idx; uint16_t vram; uint8_t *ring; };   /* ring: the 256 bytes it unpacks into (unpack_ring) */
/* the ring buffer DecompressBytecode unpacks into: ThreeStars and teamrecbuf after it, 256 bytes */
static inline uint8_t *unpack_ring(void) { return ram_bytes(RAM(ThreeStars), 0x100); }
void DecompressBytecode(uint32_t src, uint16_t vram);            /* a0, d1 */
int Opcode_CopyLiteral(struct Unpack *u);                        /* the handlers return 1 at the end code */
int Opcode_ClearBytes(struct Unpack *u);
int Opcode_FillBytes(struct Unpack *u);
int Opcode_CopyBackwardShort(struct Unpack *u);
int Opcode_CopyBackwardMedium(struct Unpack *u);
int Opcode_CopyBackwardLong(struct Unpack *u);
int Opcode_CopyBackwardExtended1(struct Unpack *u);
int Opcode_CopyBackwardExtended2(struct Unpack *u);
int Opcode_CopyBackwardReverseShort(struct Unpack *u);
int Opcode_CopyBackwardReverseMedium(struct Unpack *u);
int Opcode_CopyBackwardReverseLong(struct Unpack *u);
int CopyBackwardRun(struct Unpack *u, uint16_t count, uint8_t dist);        /* d0 = count-1, d2 = distance */
int CopyBackwardReverseRun(struct Unpack *u, uint16_t count, uint8_t dist);
void FlushOutputBuffer(struct Unpack *u);
/* ---- print94.asm: text printing ---- */
void xyVmMap(void);
/* a String's bytes read one at a time: the code's own (host bytes) or at a 68000 address, the
 * cartridge's or RAM's */
struct Text { const uint8_t *host; uint32_t at; };
static inline uint8_t text_next(struct Text *t) { return t->host ? *t->host++ : m8(t->at++); }
static inline uint16_t text_word(struct Text *t) { uint16_t hi = text_next(t); return (uint16_t)(hi << 8 | text_next(t)); }
static inline uint8_t text_byte(struct Text t, uint32_t k) { return t.host ? t.host[k] : m8(t.at + k); }   /* (byte k of it) */
static inline uint16_t text_len(struct Text t) { return (uint16_t)(text_byte(t, 0) << 8 | text_byte(t, 1)); }
/* a String of the roster set's tables (rosters.h): its bytes, and in the cartridge's roster set its
 * address (what the 68000's registers held) */
static inline struct Text roster_text(const struct RosterText *t) { return (struct Text){ t->s, t->at }; }
/* the printers, appstring and CopyString on a Text (print and the rest take a 68000 address) */
struct Text print_p(struct Text s);
struct Text printsmall_p(struct Text s);
struct Text printbig_p(struct Text s);
void appstring_p(struct Text src, uint32_t buf);
void CopyString_p(struct Text src, uint32_t dst);
void PrintCentered_p(struct Text s);
/* printsmall's registers: a1 = string, d2 = attribute, d3 = bytes left */
struct PrintState { struct Text p; uint16_t attr; uint16_t count; };
void ControlCode_SetMapAndPosition(struct PrintState *st);
void ControlCode_SetMap(struct PrintState *st);
void ControlCode_SetAttribute(struct PrintState *st);
void ControlCode_SetX(struct PrintState *st);
void ControlCode_SetY(struct PrintState *st);
void ControlCode_AddX(struct PrintState *st);
void ControlCode_AddY(struct PrintState *st);
void ControlCode_SetFont(struct PrintState *st);
void FormatAndPrintTime(uint16_t v);       /* d0 */
void printbigz(const uint8_t *s, unsigned n);
/* printbig's pen: d4 = x, d5 = y, d6 = attribute + BigFontchars */
struct BigPen { uint16_t x, y, attr; };
void PrintBigChar(uint8_t c, struct BigPen *pen);                /* d0 */
void PutBigTile(uint16_t tile, const struct BigPen *pen);        /* d3 */
uint16_t AddSmallFont(uint16_t start);     /* d4 -> d4 */
uint16_t AddFramer(uint16_t start);        /* d4 -> d4 */
uint16_t AddTeamBlock(void);               /* -> d4 */
void printz(const uint8_t *s, unsigned n);       /* inline String after the call: n bytes */
void printsmallz(const uint8_t *s, unsigned n);
void eraser(uint16_t w, uint16_t h, uint16_t attr);             /* d0, d1, d2 at printx/printy */
void Framer(uint16_t w, uint16_t h);                            /* d0, d1 */
uint16_t DecompressGraphicsPlain(uint32_t tiles, uint16_t start); /* a2, d4 -> d4 = end char */
uint16_t dobitmap(uint32_t pal, uint32_t map, uint32_t tiles, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t start, uint16_t palbits); /* a0 a1 a2 d0-d5 -> d4 */
uint32_t print(uint32_t str);                           /* a1 = String (ROM or RAM address) -> a1 after it */
uint32_t PushTime(uint16_t t);                          /* d0 -> a1 */
uint32_t PushNumber(uint16_t n);                        /* d0 -> a1 */
uint32_t PushNumberWidth(uint16_t n, uint16_t width);   /* d0, d1 -> a1 */
void appendz(const uint8_t *s, unsigned n, uint32_t buf);   /* inline String appended to a3 */
void appstring(uint32_t src, uint32_t buf);             /* a1, a3 */
void printbig(uint32_t str);                            /* a1 */
uint32_t printsmall(uint32_t str);                      /* a1 -> a1 after it */
void DoFill(uint16_t words, uint16_t vram, uint16_t tile);   /* d0, d1, d2 */
uint16_t WeightedRandomSelect(uint16_t n);              /* d0 -> d0 */
void DoDMA(uint32_t src, uint16_t words, uint16_t vram);   /* a0, d0, d1 */
void Vmaddr(uint16_t vram);                             /* d0 = VRAM address -> a0 = Vdata */
void cramfade(void);
void forceblack2(void);
void ReadJoy1(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3);
void ReadJoy2(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3);
void ReadJoy3(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3);
void ReadJoy4(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3);

/* ---- sound94.asm: the 68k half of the sound driver; the Z80 relay (z80.c) ---- */
void p_turnoff(void);
void organ_keep(void);                  /* (FIX_ORGAN, mods/nose4web/organ: the song kept over a pause's p_turnoff, and back after it) */
void organ_back(void);
void rtsfx(void);
void rtscmd10(void);
void play_sfx_or_music_track(uint16_t n);  /* d0 */
int song_playing(void);                  /* 1 while a song plays (hold.c) */
void stop_current_song(uint16_t d0);       /* d0 = the caller's d0 (its high byte leaks into an index) */
/* the sound and screen events a host can follow (the Sega CD disc's extras: mods/segacd/host/segacd.c); NULL: none. It changes
 * nothing in the game. */
enum { CD_EV_SONG, CD_EV_STOP, CD_EV_TURNOFF, CD_EV_CROWD, CD_EV_PARAGRAPH /* the scouting report's, its number */,
       CD_EV_SCREEN /* an opening screen: 0 none, 1 High Score Productions, 2 the title, 3 its credits, 4 EA SPORTS, 5 the Sega CD's license page */,
       CD_EV_SFX /* a sound effect: its id, and its track slot in bits 8-11 (8: none was free) */,
       CD_EV_SCOUT_END /* Start on the scouting report: Ron Barr stops at once */,
       CD_EV_VBLANK /* p_music_vblank: the tracks step (native/sfxall.c's copy of the driver steps with them) */ };
extern void (*cd_event_hook)(int ev, uint16_t n);
/* the rink announcer (an extension's): what the cartridge's boxes show, said aloud; it only reads, the game is unchanged. NULL: nobody listens.
 * PA_GOAL: tm the scorer's team, player him, a and b his assists (-1 none); PA_PENALTY: tm the penalized team, player him, a the penalty (its
 * Penaltylist offset), b its minutes | the penalties still to come << 8 | 1 << 16 when the next is this team's; PA_PENSHOT: tm the shooter's team,
 * player him; PA_ONEMIN: the clock reached one minute; PA_STAR: tm and player the star, a which (0-2); PA_HIGHLIGHT: a the home team, b the away team (cartridge team numbers);
 * PA_QUIET: a highlight ended or a game starts, nothing said before goes on. The game's events during a highlight (gmode gmhl) are not said */
enum { PA_GOAL, PA_PENALTY, PA_PENSHOT, PA_ONEMIN, PA_STAR, PA_HIGHLIGHT, PA_QUIET };
extern void (*pa_hook)(int ev, struct Team *tm, int player, int a, int b);
/* the goal siren, the horn at a period's end and the one minute beep (an extension's): told just before the cartridge's sound starts.
 * The cartridge's always plays (its sound RAM and the Z80's are the game's); a host that plays its own instead keeps the
 * cartridge's notes from the chips (mods/segacd/host/segacd.c segacd_ym). It changes nothing in the game. */
enum { SFX_GOAL, SFX_HORN, SFX_ONEMIN };
extern void (*sfx_hook)(int ev);
/* the crowd's moments, for NHL 95 PC's crowd (an extension's), told as they happen; the game is unchanged. PCC_TICK: each game
 * loop pass (its elapsed frames), PCC_SECOND: once a second (lldisp). The arg of a side: 0 home, 1 away */
enum { PCC_TICK, PCC_SECOND, PCC_PERIOD, PCC_FALL, PCC_BOARDFALL, PCC_CARRIERFALL /* the victim's side */, PCC_INJURY, PCC_POST,
       PCC_GOAL /* the scorer's side */, PCC_GLASS, PCC_FACEOFF, PCC_GOALIEHIT /* the goalie's side */, PCC_SHOT, PCC_SAVE,
       PCC_PENALTY /* the player's side */, PCC_PENSHOT, PCC_PENPOST, PCC_GAMEEND /* 1: the game won the cup */, PCC_POWERPLAY /* the side on the power play */,
       PCC_REFFALL, PCC_FIGHTCROWD /* a fight's cheer or boo (no PC equivalent) */,
       PCC_SONG /* an in-game song about to start (song SongNum): its SongIndex */ };
extern void (*pccrowd_hook)(int ev, int arg);
/* the host's NHL 95 PC sound effects (an extension's): a place in the game that is a routine of 95 PC's with a sound. cart: the
 * cartridge's sound that starts next (-1 none follows, -2 whichever newcheck picks); a, b, c: what 95 PC's own choice of its sound
 * reads there. Only read: the game is not changed */
enum { PCS_PUCKGET, PCS_STDEF, PCS_PUCKBODY /* a Zpos (bit 16: the player in SPAcatch), b c the puck's old Xvel Yvel */, PCS_GOALIE /* a the puck's Yvel */,
       PCS_POST, PCS_GLASS, PCS_PUCKWALL /* a the speed across the wall (>> 2), b Zpos, c 1 the puck loose */,
       PCS_PLAYERWALL /* a the speed across the wall, b impact; c 1: the referee's, the test made */, PCS_IMPACT /* a the check's impact */,
       PCS_CHECK /* a newcheck's kind: 0 checkcx, 1 a fall, 2 a fall into the boards or at the bench */, PCS_SHOT /* a passspeed */,
       PCS_WHIFF, PCS_PASS /* a the puck's hop (puckvz's high byte, signed) */, PCS_WHISTLE, PCS_BOXDOOR, PCS_BREAKAWAY, PCS_PUCKAIR,
       PCS_FACEOFF /* a the centre's frame, b his SPAcnt, c his team */, PCS_RECORD /* a the replay frame recorded (its number) */,
       PCS_REPLAY /* a the replay frame played (its number; -1 none) */, PCS_START /* a cartridge sound effect (cart) starts */ };
extern void (*pcsfx_site_hook)(int site, int cart, int a, int b, int c);
#define PCS(site, cart, a, b, c) do { if (pcsfx_site_hook) pcsfx_site_hook((site), (cart), (a), (b), (c)); } while (0)
/* (a host) 1: no anthem before this game (an international one: the national teams'); NULL: the anthem as anthem_rule() says */
extern int (*anthem_skip_hook)(uint16_t home, uint16_t away);
extern int (*anthem_hook_fn)(int home_art, int away_art);   /* anthem_rule(), the first face off of a game: the host plays the anthem (the wait is the game's: hold_anthem_frames) */
extern void (*stoppage_hook)(int pen);                      /* a whistle stops play (src/penalty.c Stop4Pen): the stoppage's penalty number, for the host's own sound; -1 the face off's drop */
/* The setup screen's options kept between runs (native/menuopts.c): SETUP_OPTS_POWER_ON after DefaultMenus (the host may put
 * back the options a player chose last time), SETUP_OPTS_MENU at each pass of the setup menu (the host keeps them). NULL in
 * the game, in tests and in netplay; only the window sets it. */
enum { SETUP_OPTS_POWER_ON, SETUP_OPTS_MENU };
extern void (*setup_options_hook)(int when);
/* (a host) after NewPO's tree: a tournament of its own, the tree and round its to set; NULL: the cartridge's */
extern void (*new_playoffs_hook)(void);
/* (a host) its own tournament: playoff_screen_hook shows its page in place of the playoff tree, the screen set up (1: shown), playoff_resolve_hook
 * settles a game played in place of ResolveGames (1: settled, its next game in the tree); NULL: the cartridge's */
extern int (*playoff_screen_hook)(void);
extern int (*playoff_resolve_hook)(void);
/* (a host) the scouting report's text: 1 leaves team's city out where the script names its city and then its nickname, for a team whose
 * city is its nickname (a country: "the Czechia Czechia"); NULL: the cartridge's */
extern int (*scout_city_skip)(uint16_t team);

/* The hat trick hats (native/hats.c): a home skater's third goal starts them (HAT_START), the next face off
 * ends them (HAT_END), and each game frame steps them (HAT_FRAME, arg = the frames since the last). NULL in
 * the game; only the host sets it. They read the game and never write it. */
enum { HAT_START, HAT_END, HAT_FRAME };
extern void (*hat_hook)(int ev, int arg);
extern void (*test_frame_hook)(void);
extern void (*debug_frame_hook)(void);          /* (a host) each frame of the game: its debug codes; NULL: none */
extern uint16_t (*period_time_hook)(void);      /* (a host) the period's length in seconds, 0: the option's; NULL: the option's */
/* the host's way to draw a skater's sprite itself (native/pcspr.c; NULL = the cartridge's). SPR_DRAW: object sc's frame is
 * about to be written to the sprite table at screen x, y (as the table has it); a non-zero return says the host draws it over
 * the picture too, and SPR_MARK then says which table entries (sc = the first, x = how many) the frame's sprites took. SPR_BOX
 * (after SPR_END, from showcrowd): crowd frame sc (1Ah-1Fh: a man in a penalty box) is about to be written; the same return
 * and SPR_MARK. */
enum { SPR_BEGIN, SPR_DRAW, SPR_MARK, SPR_END, SPR_BOX };
extern int (*spr_hook)(int ev, int sc, int16_t x, int16_t y, const struct SpriteHead *o);
/* (a host) a frame's sprites from other art than the cartridge's (mods/fight/host/fight93.c: NHL 93's fight frames, which the 94 cartridge
 * dropped): 1 with *pieces (the frame's 8 byte sprite entries, *n of them) and *tiles (the 68k bus address their tile numbers
 * count from, which the host serves to the VDP's DMA); 0 or NULL: the cartridge's */
extern int (*spr_art_hook)(uint16_t frame, const uint8_t **pieces, int *n, uint32_t *tiles);
/* (the same host) the Sega CD's own pages around the title, which the host draws: CD_TITLE_LICENSE 1: its license page before the
 * title; CD_TITLE_BEGIN 1: its title page in place of the cartridge's (the cartridge's set-up and song stay, its credits do not);
 * CD_TITLE_STEP: a frame of that page's credits, 0 at their end. NULL or 0: the cartridge's (the game is unchanged then) */
enum { CD_TITLE_LICENSE, CD_TITLE_BEGIN, CD_TITLE_STEP };
extern int (*cd_title_hook)(int what);
/* (the same host) the Sega CD's scouting report, Ron Barr's whole spiel as the disc has it: CD_SCOUT_ON 1: the disc's paragraph
 * list and text (its teams' and players' write-ups), each paragraph waiting for his voice; CD_SCOUT_FRAMES + n: the length of
 * paragraph n's voice in frames of the game (0 none), from the disc's clip, so the wait is the game's own count and not the host's
 * mixer. cd_scout_text: the disc's paragraph n (its own numbering), NULL none. NULL or 0: the cartridge's. Never on in a session
 * (the disc's report is its own text: every machine would need the disc) */
enum { CD_SCOUT_ON, CD_SCOUT_FRAMES = 0x10000 };
extern int (*cd_scout_hook)(int what);
extern uint16_t scout_voice_left;                         /* (setup.c) frames of the paragraphs' voice still to play (not Vcount: waitx sets it each frame) */
extern uint8_t scout_b_back;                  /* (the window) B and Left turn the scouting report's matchups back, as A does; Right on, as C */
/* (a host) each frame of the scouting report (1), and once as it ends (0): a host that draws it its own way reads it there,
 * on the game's thread */
extern void (*scout_frame_hook)(int up);
/* (a host, from scout_frame_hook) matchup m's (0 the teams' overall, 1-6 the positions) rating of the home (team 0) or visiting
 * (1) team's player, as the report prints it; *player his roster index (m 0: none). Nothing of the game's changes */
uint16_t scout_matchup(uint16_t m, int team, uint16_t *player);
/* (a host) an overall rating as the cards, the scouting report and the Rosters page show it: v a player's (team 0) or a team's
 * (team 1), as the cartridge prints it, -> the number shown. Only the printed number: the game's own (the scouting report's bars,
 * homerating / visrating, its comparisons) stays the cartridge's. NULL: the cartridge's number */
extern uint16_t (*overall_shown_hook)(uint16_t v, int team);
#ifdef NHL94_VANILLA
#define OVERALL_SHOWN(v, team) (v)
#else
#define OVERALL_SHOWN(v, team) (overall_shown_hook ? overall_shown_hook((v), (team)) : (v))
#endif
extern const uint8_t *(*cd_scout_text)(int n);
extern int scout_disc;                                    /* (scout.c / setup.c) this scouting report is the disc's */
extern int scout_last;                                    /* (the disc's) its last paragraph is up */
/* (the same host) the player card's picture for team's roster player: 1 with what UnpackPicture would leave in buf (the
 * tile count word, 36 tiles) and 16 colours (big-endian words) for palette 2; NULL or 0: the cartridge's */
extern int (*cd_picture_hook)(uint16_t team, uint16_t player, uint8_t *buf, uint8_t colours[32]);
/* (the same host) B on team's roster player's card: his career (the Sega CD's), the game waiting until it is closed */
extern void (*cd_career_hook)(uint16_t team, uint16_t player);
/* (a host) a player's picture drawn: its tile data (what UnpackPicture read, 0 when picturebuf was filled
 * another way), its map, the first char and the map's attribute bits (dobitmap's d4 and printa); its tiles
 * are in VRAM from that char, its map on screen. Nothing of the game's changes. */
extern void (*picture_drawn_hook)(uint32_t tiles, uint32_t map, uint16_t start, uint16_t attr);
/* the host's: nonzero skips the attract mode's second screen (ui.c HiScoreScreen; its developer's page) as if it had run to its end */
extern int (*hiscore_skip_hook)(void);
/* the host's: the title's credits from its own Strings (0 the first page, 1 the rest: title.c), NULL the cartridge's */
extern uint32_t (*title_credits_hook)(int list);
extern int (*title_strip_hook)(void);
extern int title_strip_y;
extern uint32_t picture_unpacked;          /* (the host's: the tile data UnpackPicture last read, 0 once drawn) */
extern uint32_t picture_who;               /* (the host's: team << 16 | roster slot + 1 of the last DrawPlayerPicture, 0 none) */
void ReadJoyData(void);
uint8_t ReadPad4Way1(void);                /* -> d0 */
uint8_t ReadPad4Way2(void);
uint8_t ReadPad4Way3(void);
uint8_t ReadPad4Way4(void);
uint8_t ReadPad4WayPort1(void);
uint8_t ReadPad1(void);
uint8_t ReadPad2(void);
uint8_t ReadPadA0(uint32_t port);          /* a0 -> d0 */
uint8_t ReadPad3Button(uint32_t port);     /* a0 -> d0 */
void ResetZ80Bus(void);
void p_music_vblank(void);
void z80_bus_release_delay(void);
void UploadCommandBufferToZ80(void);
void ProcessOneMusicTrack(struct TrackSlot *slot, uint16_t track);   /* a5, d7 */
void handle_command_00(uint32_t ev, uint16_t track);             /* a0 = event, d7 */
void handle_command_10(uint32_t ev, uint16_t track);
void handle_command_30(uint32_t ev, uint16_t track);
void handle_command_40(uint32_t ev, uint16_t track);
void handle_command_60(uint32_t ev, uint16_t track);
void handle_command_skip(uint32_t ev, uint16_t track);
void ReleaseChannelAndNote(struct Channel *ch);                  /* a2 */
void StopPCMChannel(void);
void UpdateChannelFrequencyAndVolume(struct Channel *ch, struct Voice *voices);   /* a2, a3 */
void SetChannelVolume(struct Channel *ch, struct Voice *voices);            /* a2, a3 */
void p_initialZ80(void);
void ClearAllTrackAndSFXSlots(void);

/* ---- hockey94.asm: the game loop, the clock, pause mode ---- */
void VBjsr(void);                                       /* the vblank interrupt: the VBint handler */
void Begin(void);                                       /* does not return */
void StartGame(void);                                   /* does not return */
void ClearShotData(void);
void restoreteams(void);
void ResetClock(void);
uint16_t GetPeriodTime(void);                           /* -> d0 */
void StartPer(void);                                    /* does not return: resets the stack */
void Gameloop(void);                                    /* does not return */
void DoGameFrame(void);
void periodicevents(void);
void CheckInjury(void);
void RestoreBenchEnergy(void);
void CheckLateGameSong(void);
void UpdateCwdExcite(void);
void updatecrowdf(void);
void clockcont(void);
void clockcont_0(void);
void demoread(void);
int EndDemoOnPress(uint16_t d1);                        /* 1 = the demo ended */
void startpause1(void);
void startpause2(void);
void startpause(void);
void startpause3(void);
void startpause4(void);
void Pausemode(void);
void Pausemode_pall(void);
struct Team *seta2(void);                               /* -> a2 */

/* ---- video94.asm: the game play display: sprites, scroll, the vblank ---- */
/* The sprite builders share three registers: a5 = the DMA list being filled (long
 * source, word length in words, word VRAM address per entry), a6 = the sprite attribute table
 * being filled, d6 = the sprite link counter. */
struct Vid { uint8_t *dma; uint8_t *sat; uint16_t link; };   /* (host bytes: DMAList and Satt hold the chip's formats) */
void VBlank(void);                                       /* the game play vblank handler */
void vb2(void);                                          /* the fades-only vblank handler */
void DumpSprites(void);
void DumpSprites2(void);
void dodmalist(void);
void SetScroll2(void);
void setvideo(void);                                     /* once per game frame: builds the lists, sets dfok */
void updatescroll(struct Vid *v);                        /* a5 */
void showref(struct Vid *v);                             /* a5 */
void checkfo(struct Vid *v);                             /* a6, d6 */
void showzam(struct Vid *v);                             /* a6, d6 */
void SetSframe(uint32_t list, int16_t x, int16_t y, uint16_t frame, uint16_t startchar, struct Vid *v);  /* a0, d0, d1, d2, d3, a6, d6 */
void showcrowd(struct Vid *v);                           /* a6, d6 */
void showclock(struct Vid *v);                           /* a5 */
void checksso(struct Vid *v);                            /* a5, a6, d6 */
void setsortcords(struct Vid *v);
void setffo(struct Vid *v);
void uppads(struct Vid *v);                              /* a5 */
void QueuePadLabel(uint16_t code, struct RinkObj *pad, struct Vid *v);       /* d1, a0, a5 */
void uppads_pd(uint16_t ch, uint16_t slot, const struct RinkObj *pad, struct Vid *v);   /* d2, d0, a0, a5 */
void addframe(struct RinkObj *o, struct Vid *v);         /* a3, a5, a6, d6 */
void addframe2(int16_t x, int16_t y, struct SpriteHead *o, struct Vid *v);   /* d0, d1, a3, a5, a6, d6 */
void find3d(int16_t *x, int16_t *y, int16_t z);          /* d0, d1, d2 -> d0, d1 ($4E20 = off screen) */
void updatesound(void);
void KillCrowd(void);

/* ---- replay94.asm: the replay recorder and viewer ---- */
void ReplayMode(void);
void getpzjoy(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3);   /* the pausing pad's joystick */
void ShowReplayIcon(void);
void EraseReplayIcon(void);
void ShowReplayBanner(void);
void EraseReplayBanner(void);
uint16_t suba4(uint32_t *frame, struct RinkObj *cam);    /* a4 = frame address (in/out), a5 = camera object -> d7 */
uint16_t adda4(uint32_t *frame, struct RinkObj *cam);    /* a4 (in/out), a5 -> d7 */
uint16_t adda42(uint32_t *frame, struct RinkObj *cam);  /* a4 (in/out), a5 -> d7 (0 at the record point) */
void adda43(uint32_t *frame);                            /* a4 += $62, wrapping */
void UpdateCameraPos(const struct RinkObj *o, struct RinkObj *cam);   /* a3, a5 */
uint16_t RevReplayAdj(uint32_t frame, struct RinkObj *cam);   /* a4, a5 -> d7 */
uint16_t RestoreReplayFrame(uint32_t frame, struct RinkObj *cam);   /* a4, a5 -> d7 (the frame's elapsed count) */
void ClampReplayView(void);
void updatereplay(void);                                 /* d7 = elapsed */

/* ---- logic94.asm: player update, input, assignments, the camera ---- */
void updateplayers(void);                                /* d7 = elapsed */
void updateanim(struct SortObj *o);                      /* a3 */
void freezewindow(void);                                /* lock the view */
void checkwindow(void);                                 /* scroll the view after the puck */
typedef uint16_t (*skate_aux)(uint16_t dir, struct SortObj *o);   /* a0 callback of skateto: d0 -> d0 */
void asswingo(struct Team *tm, struct SortObj *o);    /* a2 = team, a3 = player */
void asscenterd(struct Team *tm, struct SortObj *o);
void asscentero(struct Team *tm, struct SortObj *o);
void assgoaliectrl(struct Team *tm, struct SortObj *o);
void assgoaliecpu(struct Team *tm, struct SortObj *o);
void checkanim(struct Team *tm, struct SortObj *o);
void ClampYPosition(int16_t *d0, int16_t *d1, int16_t goalline, const struct SortObj *o);
void AdjustFacingDirection(int16_t dir, struct SortObj *o);     /* d0 */
void goaliesave(const struct PuckCross *pcross, int16_t goalline, struct SortObj *gk);   /* a0, d3, a3 */
void assgoalietopuck(struct Team *tm, struct SortObj *o);
int breakaway(struct SortObj *o);                      /* -> N flag (1 = not skating at the net) */
int BreakawayOffsidesFlagSet(struct SortObj *o);       /* -> d0 (1 = breakaway) */
void chkpuckc(struct Team *tm, struct SortObj *o);
void asspuckc(struct Team *tm, struct SortObj *o);
uint16_t asspuckc_chkdir(uint16_t dir, struct SortObj *o);   /* its skateto callback (.chkdir) */
int chk4lc(struct Team *tm, struct SortObj *o);        /* 1 = the assignment ended (CompShoot) */
int chkpk(struct SortObj *o);                          /* -> Z */
int chkpk2(struct SortObj *o);                         /* -> Z */
int chk4shot(struct SortObj *o);                       /* 1 = the assignment ended */
void CompShoot(struct SortObj *o);
int chk4pass(struct SortObj *o);                       /* 1 = the assignment ended */
uint16_t EvadePC(uint16_t dir, struct SortObj *o);
void checkob(struct SortObj *o);
void assbreakaway(struct Team *tm, struct SortObj *o);
void assnearest(struct Team *tm, struct SortObj *o);
/* the 68k's d2 at the assignment dispatch (updateplayers: 6 or 9 for a player on the ice, else a
 * pad's changed buttons): assnearest reads it when its team has the puck (a register leak) */
extern uint32_t assign_d2;
#define ASSIGN_D2_START 6                               /* (at power on) */
void check4check(struct SortObj *o);
void asspassrec(struct Team *tm, struct SortObj *o);
void SkateToTempTarget(struct SortObj *o);
void assshoot(struct Team *tm, struct SortObj *o);
void puckshootout(struct Team *tm, struct SortObj *o);
int SelectPenaltyShotSkater(void);                     /* -> N flag (1 = nobody eligible) */
void puckpenshot(struct Team *tm, struct SortObj *o);
void UpdatePenaltyShotEnd(struct SortObj *o);
void EndPenaltyShotPlay(void);
void puckfaceoff(struct Team *tm, struct SortObj *o);
void SetFaceoffComputerLine(uint16_t team, struct Team *a2, struct Team *a1);   /* d0, a2, a1 */
void StartFaceoffLineChange(uint16_t obj, struct SortObj *puck);        /* d0, a3 */
void WaitForFaceoffLineChanges(struct SortObj *puck);
void UpdateFaceoffLineChangeTimer(uint16_t off, struct SortObj *puck);  /* d0 = $40 / $42 */
void ChkGoalies(void);
void ReturnGoalies(void);
void CPgoalie(int16_t y, struct Team *a1, struct Team *a2);   /* d1, a1 = other team, a2 = team */
void CompLine(struct Team *a2, struct Team *a1);
void puckfaceoff2(struct Team *tm, struct SortObj *o);
void ResetAndSelectPlayers(struct SortObj *o);         /* a3 passes through to changeplayer */
void updatefaceoff(struct SortObj *puck);
void Endfaceoff(struct SortObj *puck);
void pucknorm(struct Team *tm, struct SortObj *puck);
void ChkOffsides(int16_t d0, struct SortObj *puck);
void ClearOffsidesIfAllPlayers(struct Team *tm, int16_t *d0);
void a2offsides(struct SortObj *pl, struct SortObj *puck);
void a2touchpuck(struct SortObj *pl, struct SortObj *puck);
void touch_list(struct Team *a0, uint16_t d0);   /* (a2touchpuck's touch list; onetimershot's with FIX_ONETIMERASSIST) */
int16_t PuckIChk(int16_t d0);                          /* d0 passes through unless the goal line is set */
void puckunflip(struct SortObj *puck);
void puckflip(int16_t d0, struct SortObj *puck);       /* d0 bit 0 flips the facing */
void puckshadow(struct Team *tm, struct SortObj *shadow);
void findpc(void);
void skateto(int16_t x, int16_t y, skate_aux aux, struct SortObj *o);   /* d0, d1, a0, a3 */
void avdgoal(int16_t *x, int16_t *y, struct SortObj *o);
void skatetopuckinit(int16_t *x, int16_t *y);
void skatetopuck(struct SortObj *o);
void assexit(struct SortObj *o);
void assinsert(uint16_t ass, struct SortObj *o);       /* d0, a3 */
void assreplace(uint16_t ass, struct SortObj *o);      /* d0, a3 */
uint16_t vtoa(int16_t x, int16_t y);       /* d0/d1 = vector -> d0 = facing 0-7, 8 = none */
void GetHot(const struct SortObj *o, int16_t *hx, int16_t *hy);  /* long on stack -> d0/d1 */
void SetSPA(struct SortObj *o, uint16_t spa);                     /* a3, d1 */
void doplayeracc(uint16_t dir, struct SortObj *o);     /* d0 */
void goalieacc(uint16_t dir, struct SortObj *o);       /* d0 */
void noturn0(uint16_t d0, int16_t d2, struct SortObj *o);
void noturn(int16_t d2, struct SortObj *o);
void playeracc(int16_t dir, struct SortObj *o);        /* d2 */
void dostop(struct SortObj *o);
void stopna(struct SortObj *o);

/* logic94: the bench, penalty box, faceoff and celebration assignments */
int check4bench(struct SortObj *o);                    /* a3; 1 = the calling assignment is over (it pops the return) */
void assbench(struct Team *tm, struct SortObj *o);
void asseben(struct Team *tm, struct SortObj *o);
void asspenalty(struct Team *tm, struct SortObj *o);
void assdopen(struct Team *tm, struct SortObj *o);
void assepen(struct Team *tm, struct SortObj *o);
void assgoaliebreakwait(struct Team *tm, struct SortObj *o);
void assfaceoff(struct Team *tm, struct SortObj *o);
void assfaceoffpl(struct Team *tm, struct SortObj *o);
void assfight(struct Team *tm, struct SortObj *o);
void fightinput(uint16_t d0, uint16_t d1, struct SortObj *o);   /* fight.c: a human fighter (d0 = direction, d1 = new buttons) */
void checkfight(struct SortObj *a2, struct SortObj *a3);        /* fight.c: two players collided: do they fight? */
uint16_t fight_frame_shown(uint16_t fr, int facedir);           /* fight.c: the cartridge frame a fight frame is drawn with (the 94 cartridge has no fight art) */
/* fight.c: fighting this game (1 NHL 93's, 2 NHL 92's, 3 hybrid: the Fighting line's style; 0 when RULE_FIGHT is off or the setup menu's
 * or the season's Fighting line says Off); the words FightAvail (the menus show a Fighting line) and FightOpt (its choice: 0 Hybrid,
 * 1 Off, 2 NHL 93, 3 NHL 92; 0 / 1 were On / Off), shared with the NHL94Genesis fight mod */
int fight_mode(void);
#define FIGHT_AVAIL 0x680                                 /* (from PALflag: the 68000 stack's far end, which the cartridge's code never reaches) */
#define FIGHT_OPT 0x682
static inline int fight_avail(void) { return r16(RAM(PALflag), FIGHT_AVAIL) != 0; }
static inline void fight_avail_set(int on) { w16(RAM(PALflag), FIGHT_AVAIL, (uint16_t)(on != 0)); }
static inline uint16_t fight_opt(void) { return r16(RAM(PALflag), FIGHT_OPT) & 3; }
static inline void fight_opt_set(uint16_t v) { w16(RAM(PALflag), FIGHT_OPT, (uint16_t)(v & 3)); }
/* RULE_FIGHT's style (1 NHL 93, 2 NHL 92, 3 hybrid) as a FightOpt value, and back (FightOpt 1, Off: 0) */
static inline uint16_t fight_opt_of(int rule) { return rule == 1 ? 2 : rule == 2 ? 3 : 0; }
static inline int fight_style_of(uint16_t opt) { static const int m[4] = { 3, 0, 1, 2 }; return m[opt & 3]; }
extern uint8_t fight_opt_kept;                            /* (optsetup.c: FightOpt came from native/menuopts.c's file, not the Game page) */
extern uint8_t setup_fight_line;                          /* (optsetup.c: the setup menu has its Fighting line, $12) */
uint8_t fight_rating(uint16_t team, uint16_t slot, uint8_t cart);  /* fight.c: a skater's fighting (even) from his cartridge value (RULE_FIGHT_RATINGS) */
/* (a host) RULE_FIGHT_RATINGS: a skater's fighting on NHL 93's scale from his name and the cartridge's value (mods/fight/host/fightrate.c); NULL: none */
extern int (*fight_rating_hook)(const char *name, int cart);
const uint8_t *spa_table_of(const struct SortObj *o);          /* fight.c: o's animation table (spa_table, or NHLPA 93's bleeding one for a player out for the game) */
int fight_bleeding(const struct SortObj *o);                   /* fight.c: o lies bleeding (out for the game with fighting: SPAinjuryfall, pf2inj) */
uint16_t fight_momentum(const struct SortObj *o, uint16_t d3); /* fight.c: d3 (Agility / Speed 0-$1E) with RULE_N4W_FIGHT_MOMENTUM's lift */
void fight_momentum_clear(void);                               /* fight.c: a new game: no fight won yet */
void fight_game_injury(struct SortObj *o);                     /* fight.c: FallDown after setInjuryType: marks o bleeding when out for the game */
#define FIGHT_BLEED_ART 0xF000u                                /* (video.c asks spr_art_hook for this + k: NHLPA 93's SPFinjury1 + k, mods/fight/host/fight93.c) */
const uint8_t *spa_table(uint16_t spa);                         /* fight.c: the animation table of a SPA (the fight animations are built there) */
void setd0player(uint16_t d0);                                  /* collide.c */
void assfwatch(struct Team *tm, struct SortObj *o);
void donothing(struct SortObj *o);                      /* a3 */
void assstanley(struct Team *tm, struct SortObj *o);
void assscore(struct Team *tm, struct SortObj *o);
void assdefo(struct Team *tm, struct SortObj *o);
void assdefd(struct Team *tm, struct SortObj *o);
void asswingd(struct Team *tm, struct SortObj *o);

/* logic94: controller input for skaters */
void doinput(uint16_t d0, uint16_t d1, uint16_t d2, uint16_t d3, int16_t d4, struct SortObj *o); /* dpad, new, changed, held, pad, a3 */
void ClampTargetY(int16_t *d0, int16_t *d1, int16_t d3, const struct SortObj *o);
int16_t getGoalieSCnum(int16_t last);                  /* d0 -> d0 */
void SetLCmode(struct SortObj *o);                     /* a3 */
void SetLCmode2(struct Team *tm);                      /* a2 */
int16_t getlchoice(int16_t choice, struct Team *tm);   /* d0, a2 -> d0 */
void lcfound(uint16_t choice, struct Team *tm, struct SortObj *o);   /* d2, a2, a3 */
void burst(struct SortObj *o);                         /* a3 */
void Acheck(struct SortObj *a0, struct SortObj *o);    /* a0 = the player held, a3 */
void dopass(struct SortObj *o);                        /* a3 */
void changeplayer(uint16_t pad, struct SortObj *o);    /* d4, a3 (sweep checks when the pad keeps its player) */
void Sweepcheck(struct SortObj *o);
void setc1player(uint16_t player);                     /* d0 */
void setc2player(uint16_t player);                     /* d0 */
int Findhittype(uint16_t dir, const struct SortObj *o); /* d0, a3 -> Z (1 = forehand) */
void SetShotMode(struct SortObj *o);
void ShotMode(uint16_t d0, uint16_t d2, struct SortObj *o);      /* dpad, changed buttons, a3 */
void setpads(int16_t pad, struct SortObj *o);          /* d4, a3 */
void doinput_cbut(uint16_t d1, uint16_t d3, struct SortObj *o);
void doinput_chkanim(struct SortObj *o);
void doinput_onetimer(uint16_t d1, int16_t d4, struct SortObj *o);
void doinput_ispc(uint16_t d0, uint16_t d1, uint16_t d2, uint16_t d3, int16_t d4, struct SortObj *o);
void doinput_islocked(uint16_t d1, int16_t d4, struct SortObj *o);
void setpassmode(struct SortObj *o);
void passmode(uint16_t d0, uint16_t d2, struct SortObj *o);
void Holdplayer(struct SortObj *o);
void faceoffinput(uint16_t d0, uint16_t d1, struct SortObj *o);
void lineinput(uint16_t d0, uint16_t d1, uint16_t d2, struct SortObj *o);
void lcfound_close(struct Team *tm);
void setlccords(struct Team *tm, uint16_t *d0, uint16_t *d1);
int16_t getlchoice2(int16_t d0, int16_t d2, struct Team *tm);
void passto(struct SortObj *rcv, struct SortObj *o);   /* a0, a3 */
void passtoa0(struct SortObj *rcv, struct SortObj *o); /* a0, a3 */
int16_t restorepl(int16_t old, int16_t new);           /* d1, d0 -> d0 */
void prepshot(struct SortObj *o);
void doshot(struct SortObj *o);
void shotdiradj(struct SortObj *o);
int16_t CalcAngleOffset(int16_t d0, int16_t d1, int16_t d2, int16_t d3, int16_t d4);   /* -> d4 */

/* ---- collide94.asm: collisions, checks, falls, the goal, the puck ---- */
void checkcoll(int16_t x, int16_t y, struct SortObj *o);          /* d2, d3, a3 */
void checkplcoll(int16_t x, int16_t y, struct SortObj *o);        /* d2, d3, a3 */
void checkcx(unsigned obj2, int16_t x, int16_t dy, struct SortObj *o);  /* d4 (object*2), d2, d5, a3 */
void newcheck(void);
void checkint(struct SortObj *a2, struct SortObj *a3);
void checkcheck(struct SortObj *a2, struct SortObj *a3, int16_t impact); /* a2, a3, d4 */
void CCStart(struct SortObj *a2, struct SortObj *a3, int16_t impact);
uint16_t CheckWeightOdds(uint16_t d0, const struct SortObj *a2, const struct SortObj *a3);   /* (native: rules.h) */
uint16_t checkagr(struct SortObj *a2, struct SortObj *a3);        /* -> d0 */
void holdcheck(struct SortObj *a2, struct SortObj *a3);
void Bcheck(struct SortObj *a2, struct SortObj *a3);
void FallDown(struct SortObj *a2, struct SortObj *a3);            /* a2 falls, a3 hit him */
void setInjuryType(struct SortObj *a2, struct SortObj *a3, uint16_t d0);
void checkwallcoll(int16_t x, int16_t y, struct SortObj *o);      /* d2, d3, a3 */
void checkgoal(struct SortObj *goal, struct SortObj *o, int16_t x, int16_t y);   /* a2, a3, d2, d3 */
uint16_t GetPeriodTimeRemaining(void);    /* -> d0 */
void checkgoalp(struct SortObj *goal, struct SortObj *o, int16_t x, int16_t y);  /* a2, a3, d2, d3 */
int CheckBump(struct SortObj *goal, struct SortObj *o);          /* a2, a3; 1 = net knocked (callers return) */
void wallcollb(int16_t c, int16_t s, struct SortObj *o);         /* d0, d1, a3 */
void wallcoll(int16_t c, int16_t s, struct SortObj *o);          /* d0, d1, a3 */
void checkpuckcoll_sfx(void);
void checkpuckcoll(struct SortObj *puck);                        /* a3 */
void puckstick(struct SortObj *p, struct SortObj *puck, uint32_t dsq);   /* a2, a3, d0 */
void puckglue(struct SortObj *p, struct SortObj *puck);          /* a2, a3 */
void puckbody(struct SortObj *p, struct SortObj *puck, uint32_t dsq);    /* a2, a3, d0 */
void puckgoalie(struct SortObj *gk, struct SortObj *puck, int16_t dx, int16_t dy); /* a2, a3, d0, d1 */
void deflect(struct SortObj *puck);                              /* a3 */
uint16_t makepde(int8_t v, struct SortObj *pl);                  /* d0, a0 -> d0 */
int16_t getpde(struct SortObj *pl);                              /* a3 -> d0 (a2 = team, d1 = pnum*2) */
void setpde(struct Team *team, int16_t d1, int16_t e);           /* a2, d1, d0 */
void setpersonel(struct Team *team);                             /* a2 */
void SetPlList(struct Team *team);                               /* a2 */
int TryAddPlayerToList(struct Team *team, uint16_t player, int slot);   /* a2, d0, d4 -> d1 (0 = not added) */
void SetupPenaltyShot(struct Team *team);                        /* a2 */
void forcepldata(struct Team *team);                             /* a2 */
void ResetBench(void);
void Setplass(struct SortObj *o);                                /* a3 */
void setplayer(uint16_t roster, struct SortObj *o);              /* d3, a3 */
uint8_t ClampNibble(uint8_t v);                                  /* d3 -> d3 */

/* ---- penalty94.asm: penalties, stoppages, the intermission and highlights ---- */
void AddPenalty(uint16_t pen, struct SortObj *o);       /* d0, a3 */
void AddPenalty2(uint16_t pen, struct SortObj *o);      /* d0, a3 */
void PenaltyManager(void);
void chkprogress(void);
uint16_t PenShotChk(uint16_t pen, struct SortObj *hit, struct SortObj *o);   /* d0, a2 = player hit, a3 = checker -> d0 */
uint8_t getBAplayerInfo(uint16_t skater, const struct SortObj *o);          /* d0, a3 -> ccr (N = no penalty shot) */
void InProgress(void);
void InProgress_ap(struct Team *tm);                       /* a2 */
void checkfornewpen(void);
void Stop4Pen(uint32_t a0, struct SortObj *o);          /* a0 = PenBuf entry + 2 (or the caller's own code), a3 */
void limitfo(void);
void UpdatePA(void);
void SetPA(uint16_t pen);                               /* d0 */
void SetPA2(void);
void PushRef(uint16_t frame);                           /* d0 */
void prefmes(int16_t pen);                              /* d0 */
void ClearPenaltyMessage(void);
void PenGoalStuff(struct Team *a1, struct Team *a2);    /* a1 = scored on team, a2 = scoring team */
void ClearPenaltyBuffer(void);
void updatepentime(void);
void updatepentime_ut(struct Team *tm);               /* a2 */
uint8_t *RemovePlayerFromList(uint8_t *a0);             /* a0 -> a0 */
void chkatop(void);
void releasepl(struct Team *tm, uint16_t d0);           /* a2, d0 = player * 2 */
uint16_t GetLowestPen(struct Team *a2, struct Team *a3);       /* -> d0 */
void updatepwrplay(void);
void ClrHor(void);
void SetHor(void);
void printscores1(void);
void printscores1_ps(struct Team *tm);            /* a2 */
void PrintTeamLogoAndScore(struct Team *tm, uint16_t logo);    /* a2, d0 */
void EASNLogo(void);
void USBoard(void);
void pplpen(struct Team *tm, uint16_t d0);              /* a2, d0 */
void linebar(uint16_t line, struct Team *tm);           /* d0, a2 */
uint16_t getlinee(uint16_t line, struct Team *tm);      /* d0, a2 -> d0 */
uint16_t AvgCline(struct Team *tm);                     /* a2 -> d0 */
void ChkShotStat(void);
struct Team *loadTeamStruct(const struct SortObj *o, struct Team **other);   /* a3 -> a2 (a1 = the other team) */
void SetupTeamForIntermission(void);
void RestoreTeamEnergy(struct Team *tm);                /* a2 */
void reenergizeteam(struct Team *tm);                   /* a2 */
void Intermission(void);
void InitScores(void);
void UpdateScores(void);
void SetScore(struct Matchup *a0);                      /* a0 = gstruct entry */
void season_ticker_score(struct Matchup *a0);           /* mods/ticker/ticker.c: the season mod's real out-of-town games (MU_REAL) */
void season_ticker_real(struct Matchup *a0);
void season_ticker_hl_result(struct Matchup *a0, uint16_t ssb_before);   /* mods/ticker/ticker.c: after a highlight (TickerHLResult): the side that scored wins, queued */
const uint8_t *season_ticker_label(const struct Matchup *gs);   /* mods/ticker/ticker.c: F/OT, F/SO for a real game's final, else NULL */
int16_t NewTicker(struct Matchup **gs);                 /* -> d3, a0 */
int16_t NewTicker2(struct Matchup **gs);
int16_t CheckGameTickerStatus(int16_t d3, struct Matchup **gs);
void NewTicker3(int16_t d3, const struct Matchup *gs);
void ClearTickerArea(void);
void SetTickerAreaPosition(uint16_t *d0, uint16_t *d1);
void Fprintsmall(uint32_t list, uint16_t n);    /* a1, d0 */
uint32_t AdvanceStringPtr(uint32_t list, uint16_t n);   /* a1, d0 -> a1 */
void DoHiLights(void);
void StartHL(struct Matchup *gs, int16_t game);         /* a0 = the game's gstruct, d1 = its number */
void StartHL2(struct Matchup *gs, int16_t game);
extern int (*hl_hold_hook)(void);                       /* a highlight's end waits while it returns 1 (the PC board's message) */

/* ---- arena94.asm: arena / faceoff animations and ChooseSong ---- */
void RunArenaAnim(void);
void NextArenaFrame(void);
void SetCameraTop(void);
void StartArenaAnim(uint16_t n);                        /* d0 */
void SetFaceoffAnim(uint16_t n);                        /* d0 */
void EndArenaAnim(void);
void ChooseSong(void);

/* ---- onetimer94.asm: the one-timer ---- */
void puckvzadj(struct SortObj *o);                      /* a3 */
void OneTimerPass(struct SortObj *o);
void OneTimerTarget(struct SortObj *o);
void assonetimer(struct Team *tm, struct SortObj *o);
uint16_t setonetimeranim(struct SortObj *o);            /* -> d1 */
int PuckOnAttackHalf(struct SortObj *o);                /* -> Z (1 = the puck is not on the attack half) */
void onetimershot(struct SortObj *a2, struct SortObj *o);
int CheckOneTimerFacing(uint16_t dir, const struct SortObj *o);   /* d0 -> Z */

/* ---- crowd94.asm: the crowd meter and hot / cold players ---- */
void LoadCrowdRec(void);
void Crowd_Noise(void);
void stopna2(struct SortObj *o);
void checkcornercoll(int16_t x, int16_t y, struct SortObj *o);   /* d2, d3, a3 */
void Create_HotCold_Table(struct Team *tm);             /* a0 */
void HotColdLoop(struct Team *tm, int16_t d1);          /* a0, d1 */
uint16_t Clamp0to100(int16_t v);                        /* d3 -> d3 */
uint8_t AttributeCalc(uint8_t v, struct SortObj *o);    /* d3, a3 -> d3 */
uint16_t NextHomeHotPlayer(struct Team **team);         /* -> d1, a1 */
uint16_t NextAwayHotPlayer(struct Team **team);
void BuildHotColdLists(void);
void SortHotColdStarters(struct Team *tm);              /* a0 */
uint16_t NextHomeColdPlayer(struct Team **team);
uint16_t NextAwayColdPlayer(struct Team **team);
uint16_t CopyHottestPlayer(void);
uint16_t CopyColdestPlayer(void);
uint16_t CompareHotColdTotals(void);                    /* -> d0 */
uint16_t GetHotColdTotal(struct Team *tm);              /* a0 -> d1 */

/* ---- period94.asm: period and game statistics ---- */
void EndShootout(void);
void ClampPositionBox(struct SortObj *o);
void ClearGameStats(void);
void AddArenaAnimSprite(uint8_t **sat, uint16_t *link);         /* a6, d6 */
void PrintPlayerNameRight(uint16_t player, struct Team *tm);   /* d0, a2 */
uint32_t SkipNameNumber(uint16_t player, struct Team *tm);   /* d0, a2 -> a1 */
void PeriodStatsScreen(void);
void StatsReport(void);
void SetStatScroll(void);
uint16_t StatScrollRow(void);                           /* -> d3 */
uint16_t StatScrollRowEnd(void);
void PrintStatScrollArrows(void);
void DisplayStats(void);
void PrintStatValue(const uint8_t *a0, struct Team *tm);
void rtsStatTables(void);
void updatePPTeamTime(void);
uint16_t GetTeamRating(struct Team *tm);                /* a2 -> d0 */
void ShortenMsgTimer(struct SortObj *o);
void ManualGoalieMenu(void);

/* ---- shootoutpath94.asm: saved lines and shootout skate paths ---- */
void ReadLineData(void);
void WriteLineData(void);
void ClearWinRecords(void);
void PSandSOpassdir(struct SortObj *o);                 /* a3 */
void StartShootoutPath(struct SortObj *o);              /* a3 passes through to NextPathPoint */
void NextPathPoint(struct SortObj *o);                  /* a3 */
void SkatePath(int16_t *x, int16_t *y, struct SortObj *o); /* d0, d1, a3 -> d0, d1 */
int ShootoutShootCheck(struct SortObj *o);              /* a3 -> Z */

/* ---- ui94.asm: unpack, rink gfx, HiScore, played-by ---- */
void UnpackPicture(uint32_t pic);                       /* a2 */
uint16_t LoadHomeTeamGfx(uint16_t start);               /* d4 -> d4 */
void PrintPlayerAssists(uint16_t player, struct Team *tm);   /* d0, a2 */
void PrintPlayerGoals(uint16_t player, struct Team *tm);   /* d0, a2 */
void PrintParenNumber(const uint8_t *table, uint16_t player);   /* a2 = team + table offset, d0 */
void PlaceBoardFall(struct SortObj *o);                 /* a3 */
uint16_t GetLeagueCrowdRecord(void);                    /* -> d0 */
uint16_t getFgtbyte(struct SortObj *a2, struct SortObj *a3);   /* -> d0 */
int chkFgtBit1(struct SortObj *a2, struct SortObj *a3);        /* -> Z flag (1 = zero) */
uint16_t RandomFaceoffAnim(void);                       /* -> d0 */
void CheckScoreLeader(void);
void DrawPlayoffSprite(void);
void HiScoreScreen(void);
struct Team *GetTeamStruct(uint16_t team);              /* d2 -> a2 */
void CountButtonPress(int16_t pad, struct SortObj *o);  /* d4, a3 */
void TerminateLogName(void);
uint32_t PlayedByHome(void);                            /* -> a1 */
uint32_t PlayedByText(uint16_t user);                   /* d0 -> a1 */
uint32_t PlayedByExit(uint32_t a1);
uint32_t PlayedByNone(void);
uint32_t PlayedByAway(void);

/* ---- helpers94.asm: leftover helpers before the title ---- */
void SetSflags8Bit1(void);
uint16_t AttribAdjust(uint16_t v);                      /* d0 -> d0 */
int PuckComingToward(struct SortObj *o);                /* a3 -> Z clear */
uint8_t ReadGoaliePulled(struct SortObj *o);            /* a3 -> ccr of tst.w tmgoalie */
void EndOneTimer(struct SortObj *o);                    /* a3 */

/* ---- title94.asm: the title and credits ---- */
void TitleScreen(void);
uint32_t CreditsPrintRow(uint32_t a1);                  /* a1 -> a1 */
int CreditsWait(void);                                  /* -> Start pressed (the 68k returns from its caller too) */
void VBlank_TitleScreen(void);
void CreditsLineScroll(void);
void CreditsScrollStep(void);

/* ---- logos94.asm: logo palettes, LeadSong, HotColdIcon ---- */
void LeadSong(void);
void ClearLeadSong(void);
void LeadSongExit(uint16_t sflags2);                    /* the sflags2 LeadSong saved */
void ClearPenalties(void);
void clrTmPdst(struct Team *tm);                        /* a0 */
void HotColdIcon(struct Team *tm);                      /* a2 */

/* ---- chgplayer94.asm: chgplayer and far thunks ---- */
void chgplayer(uint16_t pad, struct SortObj *o);        /* d4, a3 */
void rtsChgplayer(void);
void swpchk(struct SortObj *o);                         /* a3 */
void j_setc1player(uint16_t player);                    /* d0 */
void j_setc2player(uint16_t player);                    /* d0 */

/* ---- setup94.asm: the rink, teams and period setup, the front end's flow, the playoff screen ---- */
void setupice(void);
void setupice_highlight(void);
void setupIceRinkPal(void);
uint16_t setupEASportsMap(void);                            /* -> d4 */
uint16_t ReloadEnergyBarTiles(void);                    /* -> d4 */
uint16_t ReloadCrowdTiles(void);                        /* -> d4 */
uint16_t ReloadRefHorTiles(void);                       /* -> d4 */
uint16_t ReloadRefTiles(void);                          /* -> d4 */
uint16_t ReloadFaceOffTiles(void);                      /* -> d4 */
uint16_t ReloadFaceOffMap(void);                        /* -> d4 */
uint16_t setupTeamBlocksMap(uint16_t chars);            /* d4 -> d4 */
uint8_t *CopyTeamBlockMapData(uint32_t map, uint16_t team, uint16_t vram, uint8_t *dst);  /* a0, d0, d1, a1 -> a1 */
uint16_t defaultsprites(uint16_t chars);                /* d4 -> d4 */
uint16_t defaultsprites_0(uint16_t chars);               /* d4 -> d4 */
void SprSort(void);
void resetplstuff(void);
void clearTeamStats(void);                              /* falls into setteams */
void setteams(void);
void InitTeamStructure(uint16_t team, struct Team *tm);   /* d0, a2 */
void InitTeamLines(struct Team *tm);                    /* InitTeamStructure+$10, a2 */
void setplayercolors(void);
void PeriodOver(void);                                  /* does not return on the 68k */
void PeriodOver_sp(void);                           /* the intermission, then StartPer or GameOver */
void GameOver(void);                                    /* the password, the playoff screens, back to the title */
void ExitToOpening(void);                               /* restarts the front end */
void Opening(void);                                     /* none of the three returns */
void Opening2(void);
void Opening3(void);
void PlayoffScreen(void);                               /* the playoff tree */
int PlayoffScreen_jin(void);                           /* -> 1: Start (PlayoffScreen_exit) */
void PlayoffScreen_scrup(void);
void PlayoffScreen_exit(void);
void waitxc1(void);
void PlayoffScreen_doscores(const struct Matchup *gs);        /* a2 */
void PlayoffScreen_doarrow(uint16_t col);                       /* d0 */
void PlayoffScreen_doteam(uint16_t row);                      /* d1 */
void VBlank_Playoff(void);
uint32_t InitScoutingDisplay(void);                     /* -> a0 */
void UpdateScoutingDisplay(void);
void ScrollDisplayUp(void);
void EASportsScreen(void);
void UpdatePlayoffLevel(void);
void TeamIcons(void);
uint16_t DrawTeamBitmap(uint16_t team, uint16_t chars); /* d1, d4 -> d4 */
void VBlank_SetOptions(void);
void DefaultMenus(void);
void ContinuePlayoffs(void);
void NewPO(void);
void MakeTree(void);
void FigureJoy(void);
void InitializeGameStructures(void);
uint16_t GetRandomUnusedTeam(uint32_t *used);           /* d3 -> d0 */
void ReadPassBits(uint8_t *bits);                             /* a3 */
void EncodePW(void);
void WritePassBits(uint8_t *bits);                            /* a3 */
void PushBits(uint8_t *bits, uint16_t v, uint16_t range);         /* a3, d0, d1 */
void ClrPassBits(uint8_t *bits);                              /* a3 */
void SuperAdd(uint8_t *bits, uint32_t v);                     /* a3, d0 */
void SuperMult(uint8_t *bits, uint16_t m);                    /* a3, d0 */
uint16_t SuperDiv(uint8_t *bits, uint16_t div);               /* a3, d0 -> d0 */
uint16_t GetShifter(uint16_t *first_bit);               /* -> d1, d2 */
void AddPlayoffTeamStats(void);
void ReadTeamStats(void);
void ResolveGames(void);
void ShowThreeStars(void);
uint16_t TakeTopStarScore(struct Team **tm);            /* -> d0, a2 */
void CalcStarScores(uint16_t d2);                       /* d2 = extra ice time a goalie needs */
int16_t CalcTeamStarScores(struct Team *tm, struct Team *other, uint8_t **out, uint16_t mintime);   /* a2, a3, a4, d5 -> d3 */
void ShowInjuryBox(void);
void PenaltyShotBox(void);
void ShowGoalBox(void);
void box(void);
uint32_t GetPlayerName(void);                           /* -> a1 */
uint32_t getname(uint16_t player, struct Team *tm);             /* d0, a2 -> a1 */
uint32_t GetPlayerNumInitial(void);                     /* -> a1 */
uint32_t FormatPlayerNumInitial(uint16_t player, struct Team *tm);   /* d0, a2 -> a1 */
uint32_t FormatPlayerName(uint16_t player, struct Team *tm);    /* d0, a2 -> a1 */
uint32_t FormatPlayerNameLast(uint16_t player, struct Team *tm);     /* d0, a2 -> a1 */
uint32_t FormatPlayerNameShort(uint16_t player, struct Team *tm);    /* d0, a2 -> a1 */
uint32_t FormatLastName(const struct RosterText *name, uint8_t *out);   /* a0, a1 -> a1 = mesarea */
uint32_t FinalizeTextBuffer(uint8_t *end);              /* a1 -> a1 = mesarea */
const struct RosterText *GetPlayerNamePointer(uint16_t player, struct Team *tm);   /* d0, a2 -> a0 */
uint8_t *ConvertByteToDigits(uint16_t bcd, uint8_t *dst);          /* d0, a1 -> a1 */

/* ---- optsetup94.asm: the game setup screen ---- */
void GameSetUp(void);                                   /* the setup screen */
void GameSetUpMenu(void);                               /* (SEASON=1: GameSetUp after the season's jump) */
void GoNewPlayoffs(void);
void GoContinuePlayoffs(void);
uint16_t MoveMenuFrame(uint16_t line, int16_t by);      /* d7, d0 -> d7 */
void SetMenuArea(uint16_t *w, uint16_t *h);             /* -> d0, d1 */
void SetFrameRect(uint16_t line, uint16_t *w, uint16_t *h);   /* d3 -> d0, d1 */
void rtsSetup(void);
void FixModeOptions(uint16_t line);                     /* d7 */
void ChangeOption(uint16_t line, int16_t by);           /* d7, d2 */
uint16_t WrapOption(uint16_t v, int16_t by, uint16_t hi, uint16_t lo);   /* d3, d2, d4, d5 -> d3 */
void PrintOptions(uint16_t line);                       /* d7 */
void PrintOptionValue(uint16_t line);                   /* d7 */
void PrintScrollMarks(void);
void PrintOptTeamName(uint16_t line);                   /* d7 */
extern uint8_t setup_no_players;                          /* 1 (the host's): the setup menu has no Players line (optsetup.c) */
/* 1 (the host's: the window, never a session or the headless checks): the setup menu leaves out the lines the play mode does not use, as NHL 95 Genesis does
 * (optsetup.c setup_line_hidden); 0 the cartridge's menu. setup_line_hidden(d7) says a line is left out, setup_lines_shown the lines
 * there (the Rosters line too), for a host that draws the menu itself */
extern uint8_t setup_mode_lines;
int setup_line_hidden(uint16_t line);
int setup_lines_shown(void);
/* The host's Rosters line (optsetup.c): setup_rosters_want 1 asks for it under Play Mode (taken at the screen's start into
 * setup_rosters_line; d7 1 is the line), setup_rosters_text its value, setup_rosters_hook (d2 -1 or 1) changes it. 0 / NULL:
 * the cartridge's menu. setup_fast 1: the power on goes straight to the setup screen, on its Rosters line (the host's
 * change of rosters: no EA SPORTS screen, no title). */
extern uint8_t setup_rosters_want, setup_rosters_line, setup_fast;
/* The setup menu's lines shown at once (optsetup.c): 0 the cartridge's 6; a host that draws the menu itself in a taller space (its
 * own picture over the screen) sets up to 8: the lines past the cartridge's frame are printed on plane rows the screen does not show,
 * and the menu scrolls as if it showed that many */
extern uint8_t setup_rows;
/* the frame's line now (MoveMenuFrame's d7, from the screen's start) and its row on the plane (SetFrameRect's top + 1: where the
 * line's text is), for a host that draws the menu itself */
extern uint16_t setup_line;
int setup_line_row(void);
extern struct Text (*setup_rosters_text)(void);
extern void (*setup_rosters_hook)(int16_t d2);
/* The host's Link line (optsetup.c, $14, the menu's last): setup_link_want 1 asks for it (taken at the screen's start into
 * setup_link_line), setup_link_text its value, setup_link_hook (d2 -1 or 1) what Left / Right do on it */
extern uint8_t setup_link_want, setup_link_line;
extern struct Text (*setup_link_text)(void);
extern void (*setup_link_hook)(int16_t d2);
/* The host's play mode (optsetup.c): setup_extra_mode 1 adds a sixth Play Mode value, 5 (after Shootout), playing as the new
 * playoffs do (NewPO and new_playoffs_hook), its name setup_extra_mode_text; Team 1 in it steps by setup_extra_team (the team
 * after team by d2; d2 0: team itself if it may be chosen, else the first that may). 0 / NULL: the cartridge's five. */
extern uint8_t setup_extra_mode;
extern struct Text (*setup_extra_mode_text)(void);
/* Per. Length's extra choices (a host's debug aid): 0 none, 2 the cartridge's own 30 Seconds (3, else its secret code's) and
 * 5 Seconds (4: period_time_hook's). NULL in the cartridge */
extern int (*perlen_extra_hook)(void);
extern uint16_t (*setup_extra_team)(uint16_t team, int16_t d2);
extern struct Text (*setup_continue_text)(void);          /* (the host's Continue Playoffs name while its own tournament is the one saved: host NULL for the cartridge's) */
void PrintOptionNames(void);
void setoptions(void);
uint16_t ReadSetupPads(void);                           /* -> d1 */
void SetupDemo(void);
void SetupStart(void);
uint16_t LoadSetupTiles(void);                          /* -> d4 */
uint32_t SetupTilesRemap(void);                         /* (native) the visitors' TeamBitmaps colour table */
void UpdateRosterPlayers(void);
void EraseCard(void);
void DrawHomeBlock(void);
void DrawVisBlock(void);
void DrawTeamLogo(void);
void LogoBoxRight(void);
void LogoBoxHome(void);
void LogoBoxLeft(void);
void LogoBoxVis(void);
void DrawLogoBox(uint16_t chars);                       /* d4 */

/* ---- scout94.asm: the scouting report ---- */
void ScoutingReport(void);                              /* the matchups */
uint32_t ScoutCrowdRecord(void);                        /* -> a1 */
void PageMatchup(int16_t by);                           /* d0 */
uint16_t PrintMatchupRating(struct Team *tm);           /* a0 -> d0 */
void PrintTwoSpaces(void);
void DrawMatchupPictures(void);
void DrawMatchupPicture(uint32_t pic, uint16_t chars, uint16_t palbits);   /* a0, d4, d5 */
void DrawMatchupLogo(uint32_t logo, uint16_t d3, uint16_t chars, uint16_t palbits);   /* a0, d3, d4, d5 */
void DrawMatchupBitmap(uint32_t pal, uint32_t map, uint32_t tiles, uint16_t chars, uint16_t palbits);   /* a0, a1, a2, d4, d5 */
uint32_t GetTeamLogo(uint16_t *d3);                     /* d3 -> a0, d3 */
void PrintMatchupRatings(void);
void GetMatchupPlayers(void);
uint16_t GetMatchupPlayer(struct Team *tm);             /* a0 -> d0 */
void RestartAdvantageMarks(void);
void PrintAdvantageMarks(void);
struct Text GetTeamNickname(struct Team *tm);           /* a2 -> a1 */
struct Text GetTeamArena(struct Team *tm);              /* a2 -> a1 */

/* ---- records94.asm: the user records: the name entry, Record Holders ---- */
void NameEntryScreen(void);
void NameLetterGrid(void);
void NameEntryHelp(void);
void PrintNamePrompt(void);
uint16_t SyncLetterCursor(void);                        /* -> d5 */
uint16_t FindLetter(uint16_t letter);                   /* d0 -> d0 */
void PrintNameCursor(uint16_t at);                      /* d4 */
void rtsNameCursor(void);
void PrintCurLetter(uint16_t letter);                   /* d5 */
void LetterGridPos(uint16_t letter, uint16_t *w, uint16_t *h);   /* d5 -> d0, d1 */
void PrintNameLog(void);
void MoveLogArrows(void);
void PrintLogArrows(uint32_t strs);                     /* a1 */
void GetNameLength(void);
void PrintNameField(uint32_t name);                     /* a1 */
void NameEntryFramer(uint16_t w, uint16_t h);           /* d0, d1 */
void GetLogName(uint32_t dst);                          /* a1 */
void StoreUserName(void);
void WriteNameRecord(void);
void UserNameEntry(void);                               /* the name entry */
int SkipOtherUserName(int16_t dir);                     /* d0 (on the stack) -> Z: stepped */
void RecordHoldersScreen(void);                         /* the record holders */
void PrintRecordPage(void);
void PrintRecordTitles(void);
void PrintWinRecords(void);
void ClearRecordArea(uint16_t tile);                    /* d2 (not loaded: the caller's) */
void PrintPlayerRecords(void);
void PrintRecordName(uint16_t row, uint8_t user);       /* d7, a0[-1] */
void CalcWinPercents(void);
void ReadTeamRecords(void);

/* ---- cards94.asm: player cards and the save RAM records ---- */
void ResetCardTimer(void);
void PlayerCardTimer(void);
void PlayerCardScreen(void);
void wallcollduringcheck(struct SortObj *a2, struct SortObj *a3);
void setSlotBit(void);
void PrintRecordValue(uint32_t buf, uint16_t team, uint16_t player);   /* a1, d0, d1 */
void CopyString(uint32_t src, uint32_t dst);            /* a1, a3 */
void AppendNumber(uint16_t n, uint32_t buf);            /* d0, a1 */
uint16_t GetRecordValue(uint16_t team, uint16_t player, uint16_t *goalie);   /* d0, d1 -> d0, d1 */
void PrintRecordHolder(uint32_t buf, uint16_t team, uint16_t player, uint32_t rec);   /* a1, d0, d1, a0 */
void PrintRecordVs(uint32_t buf, uint16_t team, uint16_t player, uint32_t rec);
void AppendRecordHolder(uint32_t buf, uint16_t team, uint16_t player, uint32_t rec);
void AppendRecordVs(uint32_t buf, uint16_t team, uint16_t player, uint32_t rec);
void ReadPlayerRecord(uint32_t slot, uint16_t team, uint32_t buf);
void PlayerRecordIO(uint32_t slot, uint16_t team, uint32_t buf);   /* d0, d1, a0 */
void WritePlayerRecord(uint32_t slot, uint16_t team, uint32_t buf);
void ReadCrowdRecord(uint32_t team, uint32_t buf);     /* d1, a0 */
void CrowdRecordIO(uint32_t team, uint32_t buf);        /* d1, a0 */
void WriteCrowdRecord(uint32_t team, uint32_t buf);
void ReadTeamRecord(uint32_t team, uint32_t buf);
void TeamRecordIO(uint32_t team, uint32_t buf);        /* d1, a0 */
void WriteTeamRecord(uint32_t team, uint32_t buf);
void WriteNameLog(void);
void ReadNameLog(void);
void NameLogIO(void);
void UpdateRecords(void);
void UpdateTeamRecord(uint32_t buf, uint32_t rec_no, uint16_t other, uint16_t team, uint16_t vs, struct Team *a1, struct Team *a2);       /* a0, d1, d2, d3, d4, a1, a2 */
void UpdateCrowdRecord(uint32_t buf, uint32_t team, uint16_t opp, uint16_t user, uint16_t opp_user, uint16_t goalies, struct Team *tm);     /* a0, d1, d2, d4, d5, d6, a1 */
void UpdatePlayerRecords(uint32_t team, uint32_t buf, struct Team *tm, uint16_t goalies, uint16_t opponent);     /* d1, a0, a2, d5, d6 */
void CountGoalies(void);
void CountPlayers(void);                                /* and sram94: the save records */
void AppendUserName(uint32_t buf, uint16_t user);       /* a1, d2 */
void PlayerCards(void);                                 /* the player cards */
void WrapCardIndex(uint16_t idx);                       /* a0 (a RAM word) */
void DrawPlayerCard(uint16_t idx);                      /* a0 (a RAM word) */
void PrintCardRecords(void);
void ClearCardText(uint16_t x, uint16_t y);             /* d0, d1 */
void PrintCrowdRecordLine(uint16_t x, uint16_t y, uint8_t value, uint8_t holder, uint8_t vsuser, uint8_t vsteam);
void PrintSaveRecordLine(uint16_t x, uint16_t y, uint8_t value, uint8_t holder, uint8_t vsuser, uint8_t vsteam);
void PrintGoalRecordLine(uint16_t x, uint16_t y, uint8_t value, uint8_t holder, uint8_t vsuser, uint8_t vsteam);
void PrintCardRecordLine(uint16_t x, uint16_t y, uint8_t value, uint8_t holder, uint8_t vsuser, uint8_t vsteam);   /* d0-d5 */
void AppendTeamName(uint16_t team, uint32_t buf);       /* d0, a1 */
void PrintOverallRating(uint16_t player, uint16_t x, uint16_t y);   /* d0, d1, d2 */
void PrintStartingLine(uint16_t x, uint16_t y);         /* d0, d1 */
uint16_t CalcAttrib(uint16_t player, struct Team *tm, uint32_t mask, uint16_t *div);   /* d0, a2, d4 -> d0, d1 */
void PrintCardPosition(uint16_t player, uint16_t x, uint16_t y);    /* d0, d1, d2 */
void PrintTeamRating(uint16_t x, uint16_t y);           /* d0, d1 */
void PrintCardTeam(uint16_t y);                         /* d1 */
void PrintCentered(uint32_t s);                         /* a0 */
void GetJerseyString(uint16_t player, uint32_t buf);    /* d0, a1 */
void PrintGoalsAssists(uint16_t player, uint16_t x, uint16_t y);    /* d0, d1, d2 */
void PrintSaves(uint16_t player, uint16_t x, uint16_t y);           /* d0, d1, d2 */
uint32_t DrawPlayerPicture(uint16_t player, uint16_t team);   /* d0, d1 -> a0 */
void DrawPictureBox(void);
struct Team *GetCardTeam(void);                         /* -> a0 */
void TrimSpaces(uint32_t str);                          /* a2 */
uint16_t GetCardPlayer(void);                           /* -> d0 */
void BuildCardPlayerLists(void);
void BuildCardPlayerList(struct Team *tm, uint8_t *list);     /* a0, a1 */

/* ---- stats94.asm: the statistics and menu screens ---- */
void ShowScores(void);                                  /* the other scores */
void UpdateScoresScroll(void);
void UpdateVertScrollReg(void);
void DisplayGameInfo(uint16_t n);
void PrintGameInfo(uint16_t team, uint16_t score);
void DrawScrollArrows(void);
/* the line editor's d6 and d7 across its routines: the player under the cursor and the attribute
 * he was printed with (kept in a native state with the rest) */
extern uint16_t le_player, le_attr;
void LineEditor(struct Team *tm);                       /* a2: the line editor */
int LineEditorRedraw(struct Team *tm);
int LineEditorMenu(struct Team *tm);
int SelectLinePlayer(struct Team *tm);
void PrintAttribHeader(struct Team *tm);
void DrawLineIcons(struct Team *tm);
void DrawLineIcon(uint16_t line, struct Team *tm);
void ClearLineArea(void);
void DrawTeamScreen(struct Team *tm);
void ClearLineEditorTop(void);
void ClearMenuFlags(void);
int LineEditorExit(struct Team *tm);
void SetLineSlot(uint8_t player, uint16_t slot, struct Team *tm);
void DecodeTeamLines(struct Team *tm);                  /* a2 */
void EncodeTeamLines(struct Team *tm);                  /* a2 */
void TeamRosterScreen(struct Team *tm);                 /* a2: the team roster */
void CheckPlayerListScroll(struct Team *tm);
void UpdatePlayerListScroll(uint16_t v, struct Team *tm);   /* d0, a2 */
void StopPlayerListScroll(void);
void DisplayPlayerListUp(uint16_t page, struct Team *tm);
void DisplayPlayerListDown(uint16_t page, struct Team *tm);
void DisplayPlayerList(struct Team *tm);
void GetNameandAttrib(uint16_t player, uint32_t sel, struct Team *tm);   /* d0, d4, a2 */
void AttribStatus(uint16_t player, struct Team *tm);
void AttribEnergy(uint16_t player, struct Team *tm);
void AttribFighting(uint16_t v, uint16_t div);          /* d0, d1 */
void AttribRating(uint16_t v, uint16_t div);            /* d0, d1 */
void AttribPrintPct(uint16_t v);
void AttribHanded(uint16_t v);
void AttribWeight(uint16_t v);
void ScoringSummaryScreen(void);
void CheckScoringScroll(void);
void UpdateScoringScroll(uint16_t v);                   /* d0 */
void DrawScoringRowUp(uint16_t entry);
void DrawScoringRowDown(uint16_t entry);
void DrawScoringRow(uint16_t at);                       /* d3 */
void PrintScorerName(uint8_t player, struct Team *tm);  /* d0, a2 */
void PenaltySummaryScreen(void);
void CheckPenaltyScroll(void);
void UpdatePenaltyScroll(uint16_t v);                   /* d0 */
void DisplayPenaltyLineUp(uint16_t entry);
void DisplayPenaltyLineDown(uint16_t entry);
void DisplayPenaltyEntry(uint16_t at);                  /* d3 */
void DrawScrollArrowsPenalty(void);
/* the Playoff Stats title in its place (a host's tournament: its own name), host NULL: the cartridge's. NULL in the cartridge */
extern struct Text (*playoff_stats_title)(void);
void PlayoffStatsScreen(void);                          /* the player stats lists */
void PlayerStatsScreen(struct Team *tm);                /* a2 */
void PlayerStatsList(struct Team *tm, int playoff);     /* a2, d7 */
void UpdateStatsListScroll(struct Team *tm, int playoff);
void SetStatsListScrollReg(void);
void DrawStatsRowUp(struct Team *tm, int playoff);
void DrawStatsRowDown(struct Team *tm, int playoff);
void DrawStatsList(struct Team *tm, int playoff);       /* a2, d7 */
void DrawStatsRow(uint16_t row, struct Team *tm, int playoff);   /* d3, a2, d7 */
uint16_t GetStatColumn(uint16_t player, uint16_t col, struct Team *tm, int playoff);   /* d0, d1, a2, d7 -> d2 */
uint16_t ReadStatColumn(uint16_t player, uint16_t col, struct Team *tm, int playoff);   /* d0, d1, a2, d7 -> d2 */
uint16_t GetStatsValue(uint16_t at, uint16_t off, uint16_t v);   /* d1, d0, d2 -> d2 */
void DrawStatsListArrows(void);
void CrowdMeterScreen(void);
void PrintCrowdMeter(void);
void PrintCrowdDB(uint16_t level);                      /* d0 */
uint16_t SetupScreen(uint16_t row, uint16_t rows);      /* d0, d1 -> d4 */
void ExitStatsScreen(void);                             /* falls into ReloadRinkGraphics */
void ReloadRinkGraphics(void);
int fo_window_pending(void);                              /* (logic.c: an extension's rule's face off window still to open) */
void TimeoutMenu(struct Team *tm);                      /* a2 */
void Pausemode_go(struct Team *tm);                 /* a2 */
void Pausemode_gnum(struct Team *tm);
uint16_t GetGoalieCount(struct Team *team);             /* a2 -> d0 */
uint16_t GetDefenseStart(struct Team *tm);              /* a2 -> d0 */
uint16_t GetForwardCount(struct Team *tm);              /* a2 -> d0 */
uint16_t GetPlayerCount(struct Team *team);             /* a2 -> d0 */
uint16_t Pausemode_rjoy(uint16_t *d0, uint16_t *d2, uint16_t *d3);   /* -> d1 */

/* ---- shootout94.asm: the shootout ---- */
void ShootoutModeBox(void);
void ClearShootout(void);
void NextShooter(struct SortObj *o);                    /* a3 passes through to StartShootoutPath */
void CountShootoutGoals(void);
void InitShooters(void);
void ShootoutWonBy(void);
void ShootoutShooters(struct Team *tm);                 /* a2, the shootout shooters */
void ShooterSelectList(struct Team *tm);
void PrintShooterList(struct Team *tm);
void ShootersBackground(struct Team *tm);
void ClearShooterScreen(void);
void ResetShooterScroll(void);
void PrintShooterSlots(void);
void PrintShooterBox(struct Team *tm);
void PrintShooterNames(struct Team *tm);

/* ---- menu94.asm: the menus ---- */
uint16_t Pausemode_top(uint32_t items, uint32_t draw);  /* a0, a1 (falls into DrawMenuScreen) -> d1 */
uint16_t DrawMenuScreen(void);                          /* -> d1 */
void SetMenuPrintX(void);
int HandleMenuInput(uint16_t *d1);                      /* d1 = pad -> Z (1 = leave the menu), d1 */
uint16_t Pausemode_Pmenu(void);                     /* -> d1 */
uint32_t PrintMenuItem(uint32_t item);                  /* a1 -> a1 */
extern const uint8_t *(*menu_item_text_hook)(uint32_t item);   /* (a host's own String for menu item a1, NULL the ROM's) */
void PutTeamBlock(uint16_t off);                        /* d0 */
void MenuWaitVblank(void);

/* ---- sram94.asm: save RAM ---- */
void InitSaveRAM(void);
void SRAMWaitVblank(void);
void VBcount(void);
void ValidateSRAM(void);
void ClearSRAM(void);
void WriteSRAM(uint32_t at, uint32_t count, uint32_t src);  /* d0, d1, a0 */
void MakeSRAMChecksum(void);
void ReadSRAM(uint32_t at, uint32_t count, uint32_t dst);   /* d0, d1, a0 */
void KeepRetailSave(void);                              /* (SEASON=1: a cartridge save kept in the season save) */

/* ---- fourway94.asm: four way play ---- */
void Detect4WayPlay(void);
void Set4WayPlayerStub(struct SortObj *o);              /* a3 (an rts) */

/* ---- dispatch: the C side of jsr (a0) and of the stack resets (dispatch.c) ---- */
void run68k(void (*entry)(void));                       /* call entry, and whatever restart_at names after it */
void restart_at(void (*entry)(void));                   /* drop the C stack and continue at entry */
void run68k_unwind(void);                               /* (weak) restart_at dropped the C frames above run68k: lockstep follows */
void call68k(uint32_t addr);
void call68k_missing(uint32_t addr);
extern int (*call68k_far_hook)(uint32_t addr);       /* (an address past the cartridge: the season code's, mods/season/season_rt.c) */
