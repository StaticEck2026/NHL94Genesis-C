/* The new voice clips: mods/voice-clips (clips.csv and its WAVs, original voices made for this project), played where the
 * retail voices have no clip of their own (voiceclips.h). The folder is data, and hostile like any file: clips.csv is read
 * with a strict reader (12 known columns, quoted fields, no line longer than LINE_MAX), a clip's path must stay inside the
 * folder, and each WAV's RIFF header is checked (PCM, one channel, 16 bit, the role's rate, at most CLIP_MAX_S long, its
 * data inside the file), or a FLAC's STREAMINFO (the same, its sample count known, the file at most FLAC_MAX_BYTES; decoded by
 * dr_flac, native/flacdec.c, to exactly those samples), before the row is kept. The format is the file's first bytes, never its name. The rink announcer's and the highlights host's clips are small and are read
 * with the index; the scouting host's (about 700 MB in all) are read only for the report on screen, on a thread of their
 * own, and a clip not read in time is left out (the disc's paragraph plays instead): the game never waits on a file.
 * Which clip a team gets is looked up through clips.csv's set, team and kind columns (a scouting player by the player column: his name), never by building a file name. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <sys/stat.h>
#include <dirent.h>
#include "game.h"
#include "rom.h"
#include "rosters.h"
#include "native.h"
#include "symbols_gen.h"
#include "voiceclips.h"
#include "flacdec.h"

#define LINE_MAX 4096                       /* a clips.csv line (the longest has about 400 bytes) */
#define ROWS_MAX 4096
#define CLIP_MAX_S 40                       /* a clip's longest: longer is refused */
#define FLAC_MAX_BYTES (4L << 20)           /* a FLAC file's largest (the largest clip is about 0.5 MB): bigger is refused unread */
#define SHORT_RATE 11025                    /* the rink announcer's and the highlights host's (native/announcer.c's RATE) */
#define SCOUT_RATE 16276                    /* the scouting host's (the Sega CD's RF5C164, native/segacd.c's VOICE_RATE) */
#define SCOUT_BYTES (24L << 20)             /* the scouting clips held at once (a report needs at most 14, about 11 MB) */
#define PATHMAX 1024

enum { K_TEA, K_FRM, K_PEN, K_COR, K_RNK, K_AWA, K_HOM, K_WELCOME, K_TEAM, K_PLAYER, K_KINDS };
static const char *const kind_name[K_KINDS] = { "TEA", "FRM", "PEN", "COR", "RNK", "AWA", "HOM", "welcome", "team", "player" };
static const char *const role_name[VC_ROLES] = { "rink-announcer", "highlights-host", "scouting-host" };
static const char *const columns[12] = { "clip", "role", "kind", "set", "team", "slot", "number", "player", "text said",
                                         "length in seconds", "game file", "master file" };

struct row {
    char clip[32], set[32], team[8];
    uint8_t role, kind;
    char who[40], last[24], first;          /* (a scouting player) who the clip is about: his name as name_key makes it, his
                                             * surname's and his first name's first letter (name_parts) */
    char *text;                             /* (scouting) the words, folded for the text player's font, "\r\n" at the end */
    char path[PATHMAX];
    long data_at, samples;                  /* the samples: how many (a WAV's: where in the file) */
    uint8_t flac;                           /* the file is FLAC (by its first bytes), else WAV */
    int16_t *pcm;                           /* read (short clips: with the index; scouting: for the report on screen) */
    SDL_atomic_t ready;                     /* (scouting) pcm is read */
};

static struct {
    SDL_atomic_t on, found, searched;
    SDL_mutex *lock;                        /* (the scouting clips: the reader thread and the game's) */
    struct row *rows;
    int n;
    int log;
    int refused;                            /* (the last folder read: its rows refused) */
    char dir[PATHMAX];
    long scout_bytes;
    /* the report on screen: the paragraphs that take a new clip, in the order the screen says them */
    struct { int n, idx, used, silent; } want[16];   /* (silent: a modern set's paragraph with no clip says nothing) */
    int nwant, gen;
} V;

void voiceclips_log(const char *fmt, ...)
{
    if (!V.log) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "voice: frame %ld ", native_frames());
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

/* ---- clips.csv ---- */
/* one line's fields (quoted, "" a quote); 0 when the line is bad (an open quote, too many fields, a field too long) */
static int csv_fields(const char *line, char f[12][LINE_MAX / 4], int *nf)
{
    int k = 0;
    const char *p = line;
    for (;;) {
        if (k >= 12) return 0;
        size_t m = 0;
        if (*p == '"') {
            p++;
            for (;;) {
                if (!*p) return 0;                          /* (no embedded newlines in these rows) */
                if (*p == '"') { if (p[1] == '"') { p += 2; if (m + 1 >= LINE_MAX / 4) return 0; f[k][m++] = '"'; continue; } p++; break; }
                if (m + 1 >= LINE_MAX / 4) return 0;
                f[k][m++] = *p++;
            }
            if (*p && *p != ',') return 0;
        } else {
            while (*p && *p != ',') { if (*p == '"' || m + 1 >= LINE_MAX / 4) return 0; f[k][m++] = *p++; }
        }
        f[k++][m] = 0;
        if (!*p) break;
        p++;                                                /* (the comma) */
    }
    *nf = k;
    return 1;
}

/* a clip's path from the folder: letters, digits, _ - . and /, no "..", not absolute */
static int safe_path(const char *p)
{
    if (!*p || *p == '/' || strstr(p, "..") || strlen(p) > 200) return 0;
    for (; *p; p++) if (!isalnum((unsigned char)*p) && !strchr("_-./", *p)) return 0;
    return 1;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* the WAV's header: PCM, mono, 16 bit, rate; its data inside the file and at most CLIP_MAX_S long. 0: refused (why) */
static int wav_check(const char *path, unsigned rate, long *data_at, long *samples, const char **why)
{
    FILE *f = fopen(path, "rb");
    if (!f) { *why = "no file"; return 0; }
    uint8_t h[512];
    size_t got = fread(h, 1, sizeof h, f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    *why = "not a RIFF WAVE";
    if (got < 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4) || size < 12) return 0;
    long at = 12, n = (long)got;
    int fmt = 0;
    while (n - at >= 8) {
        uint32_t len = le32(h + at + 4);
        if (!memcmp(h + at, "fmt ", 4)) {
            if (len < 16 || len > (uint32_t)(n - at - 8)) { *why = "a bad fmt chunk"; return 0; }
            const uint8_t *c = h + at + 8;
            if (le16(c) != 1) { *why = "not PCM"; return 0; }
            if (le16(c + 2) != 1) { *why = "not mono"; return 0; }
            if (le32(c + 4) != rate) { *why = "the wrong rate"; return 0; }
            if (le16(c + 14) != 16) { *why = "not 16 bit"; return 0; }
            fmt = 1;
        } else if (!memcmp(h + at, "data", 4)) {
            if (!fmt) { *why = "data before fmt"; return 0; }
            long from = at + 8;
            if (len & 1 || (long)len > size - from) { *why = "cut short"; return 0; }
            if (len < 4) { *why = "empty"; return 0; }
            if ((long)len / 2 > (long)rate * CLIP_MAX_S) { *why = "longer than 40 s"; return 0; }
            *data_at = from;
            *samples = (long)len / 2;
            return 1;
        }
        if (len > (uint32_t)(n - at - 8)) break;            /* (a chunk past the first 512 bytes: no data chunk in reach) */
        at += 8 + (long)len + (len & 1);
    }
    *why = "no data chunk";
    return 0;
}

static int16_t *wav_read(const struct row *r)
{
    FILE *f = fopen(r->path, "rb");
    if (!f) return NULL;
    int16_t *pcm = malloc((size_t)r->samples * sizeof *pcm);
    uint8_t *b = malloc((size_t)r->samples * 2);
    int ok = pcm && b && fseek(f, r->data_at, SEEK_SET) == 0 && fread(b, 2, (size_t)r->samples, f) == (size_t)r->samples;
    fclose(f);
    for (long i = 0; ok && i < r->samples; i++) pcm[i] = (int16_t)le16(b + 2 * i);
    free(b);
    if (!ok) { free(pcm); return NULL; }
    return pcm;
}

/* a FLAC file's STREAMINFO: mono, 16 bit, the rate, its sample count known, not 0 and at most CLIP_MAX_S long; the file at most
 * FLAC_MAX_BYTES. Nothing is decoded and nothing the size of the clip allocated. 0: refused (why) */
static int flac_check(const char *path, unsigned rate, long *samples, const char **why)
{
    struct stat st;
    if (stat(path, &st) || st.st_size < 0) { *why = "no file"; return 0; }
    if ((long long)st.st_size > FLAC_MAX_BYTES) { *why = "bigger than 4 MB"; return 0; }
    unsigned r, ch, bits;
    uint64_t n;
    flacdec *d = flacdec_open(path, &r, &ch, &bits, &n);
    if (!d) { *why = "a bad FLAC header"; return 0; }
    flacdec_close(d);
    if (ch != 1) { *why = "not mono"; return 0; }
    if (bits != 16) { *why = "not 16 bit"; return 0; }
    if (r != rate) { *why = "the wrong rate"; return 0; }
    if (n == 0) { *why = "empty"; return 0; }       /* (0: the count unknown, or no samples; our files always carry it) */
    if (n > (uint64_t)rate * CLIP_MAX_S) { *why = "longer than 40 s"; return 0; }
    *samples = (long)n;
    return 1;
}

/* its samples, all of them and no more: exactly the count its header gave (a frame with a bad CRC, or a file cut short, gives
 * fewer; data past the count is refused too). NULL: unreadable */
static int16_t *flac_read(const struct row *r)
{
    unsigned rate, ch, bits;
    uint64_t n;
    flacdec *d = flacdec_open(r->path, &rate, &ch, &bits, &n);
    if (!d) return NULL;
    int16_t *pcm = NULL;
    if (ch == 1 && bits == 16 && r->samples > 0 && n == (uint64_t)r->samples && (pcm = malloc((size_t)r->samples * sizeof *pcm))) {
        int16_t more[64];
        if (flacdec_read(d, pcm, n) != n || flacdec_read(d, more, 64) != 0) { free(pcm); pcm = NULL; }
    }
    flacdec_close(d);
    return pcm;
}

/* dir/name into out; 0 when it would not fit */
static int join_path(char *out, size_t cap, const char *dir, const char *name)
{
    size_t a = strlen(dir), b = strlen(name);
    if (a + 1 + b + 1 > cap) return 0;
    memcpy(out, dir, a); out[a] = '/'; memcpy(out + a + 1, name, b + 1);
    return 1;
}

/* a clip's file, by its first bytes (never its name): FLAC ("fLaC") or WAV ("RIFF" ... "WAVE"); its header checked as above. A
 * name that is not there is tried with the other extension (.flac for .wav, .wav for .flac): an old folder of WAVs with the new
 * clips.csv, or the reverse, still plays (path then names the file used; was: the name it was given, else empty) */
static int clip_check(struct row *r, unsigned rate, char *was, size_t wcap, const char **why)
{
    was[0] = 0;
    FILE *f = fopen(r->path, "rb");
    if (!f) {
        size_t len = strlen(r->path);
        const char *other = len > 5 && !strcmp(r->path + len - 5, ".flac") ? ".wav" : len > 4 && !strcmp(r->path + len - 4, ".wav") ? ".flac" : NULL;
        if (other) {
            char alt[PATHMAX];
            size_t stem = len - (other[1] == 'w' ? 5 : 4);
            size_t olen = strlen(other);
            if (stem + olen < sizeof alt && stem + olen < sizeof r->path && len < wcap) {
                memcpy(alt, r->path, stem); memcpy(alt + stem, other, olen + 1);
                if ((f = fopen(alt, "rb"))) { memcpy(was, r->path, len + 1); memcpy(r->path, alt, stem + olen + 1); }
            }
        }
        if (!f) { *why = "no file"; return 0; }
    }
    uint8_t h[12];
    size_t got = fread(h, 1, sizeof h, f);
    fclose(f);
    if (!got) { *why = "empty"; return 0; }
    if (got >= 4 && !memcmp(h, "fLaC", 4)) { r->flac = 1; return flac_check(r->path, rate, &r->samples, why); }
    if (got >= 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) { r->flac = 0; return wav_check(r->path, rate, &r->data_at, &r->samples, why); }
    *why = "not a FLAC or WAV file";
    return 0;
}

static int16_t *clip_read(const struct row *r) { return r->flac ? flac_read(r) : wav_read(r); }

/* the text player's font is the cartridge's small one (ASCII): the few foreign letters in club and place names are shown as
 * their plain letter (display only: the voice says them as they are). One that was saved twice as UTF-8 ("Ã¬") is read as the
 * letter it was. 0 for a code point the font cannot show */
static char fold_cp(unsigned cp)
{
    static const char *const latin1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";   /* U+00C0 ... U+00FF */
    if (cp >= 0x20 && cp < 0x7F) return (char)cp;
    if (cp >= 0xC0 && cp <= 0xFF) return latin1[cp - 0xC0];
    if (cp >= 0x100 && cp <= 0x17F) {                      /* Latin Extended-A: the letter without its mark */
        static const char ext[] = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
        return ext[cp - 0x100];
    }
    if (cp == 0x2018 || cp == 0x2019) return '\'';
    if (cp == 0x2013 || cp == 0x2014) return '-';
    return 0;
}
static int utf8(const unsigned char **p)
{
    const unsigned char *s = *p;
    if (s[0] < 0x80) { *p += 1; return s[0]; }
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) { *p += 2; return (s[0] & 0x1F) << 6 | (s[1] & 0x3F); }
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) { *p += 3; return (s[0] & 0x0F) << 12 | (s[1] & 0x3F) << 6 | (s[2] & 0x3F); }
    *p += 1;
    return -1;
}
/* the words as the text player can type them, or NULL when one cannot be: a character the font lacks, or one the text player
 * takes as a control (src/setup.c's UpdateScoutingDisplay: a word starting with _ { + } $ [ ] < > | \ @ # % = * ^ ; puts in
 * the team's data; '!' anywhere skips the disc's line join; print's '@' and '^' are a blank tile and a skip; a byte of $80
 * or more starts a new position; CR ends the paragraph). why: the first fault */
static char *fold_text(const char *in, const char **why)
{
    size_t n = strlen(in);
    char *out = malloc(n + 4);
    if (!out) { *why = "out of memory"; return NULL; }
    size_t k = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (*p) {
        int cp = utf8(&p);
        if ((cp == 0xC2 || cp == 0xC3) && *p) {             /* (UTF-8 saved twice: two code points of Latin-1 for one letter) */
            const unsigned char *q = p;
            int c2 = utf8(&q);
            if (c2 >= 0x80 && c2 <= 0xBF) { cp = (cp & 0x1F) << 6 | (c2 & 0x3F); p = q; }
        }
        char c = cp < 0 ? 0 : fold_cp((unsigned)cp);
        if (!c) { free(out); *why = "a letter the font cannot show"; return NULL; }
        int word_start = !k || out[k - 1] == ' ';
        if (strchr("&>\\^`|~", c)) { free(out); *why = "a character the font has no letter for"; return NULL; }   /* (the small font's blanks) */
        if (c == '!' || c == '@' || (word_start && strchr("_{+}$[]<>|\\#%=*;", c))) { free(out); *why = "a character the text player takes as a control"; return NULL; }
        out[k++] = c;
    }
    while (k && out[k - 1] == ' ') k--;
    if (!k) { free(out); *why = "no words"; return NULL; }
    memcpy(out + k, "\r\n", 3);
    return out;
}

/* a team's record as the screen writes it, "6-21-1", where the host says it "6, 21 and 1" (Abdul): "are W, L and O," and
 * "went W, L and O," in the folded words, in place */
static void records_dashed(char *t)
{
    static const char *const verbs[2] = { "are ", "went " };
    for (int v = 0; v < 2; v++)
        for (char *p = t; (p = strstr(p, verbs[v])) != NULL; ) {
            char *q = p + strlen(verbs[v]), *o = q;
            int len[3], ok = 1;
            for (int i = 0; i < 3 && ok; i++) {
                if (!isdigit((unsigned char)*q)) { ok = 0; break; }
                char *e = q;
                while (isdigit((unsigned char)*e)) e++;
                len[i] = (int)(e - q);
                static const char *const sep[3] = { ", ", " and ", "," };
                if (strncmp(e, sep[i], strlen(sep[i])) != 0) { ok = 0; break; }
                q = e + (i < 2 ? strlen(sep[i]) : 0);
            }
            if (!ok) { p = o; continue; }
            char rec[40];
            const char *a = o, *b = strstr(o, ", ") + 2, *c = strstr(b, " and ") + 5;
            snprintf(rec, sizeof rec, "%.*s-%.*s-%.*s", len[0], a, len[1], b, len[2], c);
            size_t rl = strlen(rec);
            memmove(o + rl, q, strlen(q) + 1);           /* (shorter: in place) */
            memcpy(o, rec, rl);
            p = o + rl;
        }
}

/* a player's name as both sides are compared: its letters and digits, lower case, of the folded text ("J.T. Miller",
 * "JT Miller" and "jt miller" are one man); 0 when nothing is left or it does not fit */
static int name_key(const char *s, char *key, int cap)
{
    int k = 0;
    for (; *s && *s != '\r'; s++)
        if (isalnum((unsigned char)*s)) { if (k >= cap - 1) return 0; key[k++] = (char)tolower((unsigned char)*s); }
    key[k] = 0;
    return k > 0;
}

/* and its parts: the whole (name_key), the last word's (the surname), the first letter */
static int name_parts(const char *s, char *who, int cap, char *last, int lcap, char *first)
{
    if (!name_key(s, who, cap)) return 0;
    const char *e = s + strcspn(s, "\r"), *w = e;
    while (w > s && w[-1] == ' ') w--, e--;
    while (w > s && w[-1] != ' ') w--;
    char word[64];
    snprintf(word, sizeof word, "%.*s", (int)(e - w), w);
    if (!name_key(word, last, lcap)) snprintf(last, (size_t)lcap, "%s", who);
    *first = who[0];
    return 1;
}

/* a cut down surname is still his ("Vanbiesbrk", the cartridge's 15 letters, is "Vanbiesbrouck"): a's letters, in order, in b */
static int within(const char *a, const char *b)
{
    for (; *a && *b; b++) if (*a == *b) a++;
    return !*a;
}

static int role_of(const char *s) { for (int i = 0; i < VC_ROLES; i++) if (!strcmp(s, role_name[i])) return i; return -1; }
static int kind_of(const char *s) { for (int i = 0; i < K_KINDS; i++) if (!strcmp(s, kind_name[i])) return i; return -1; }
static int kind_ok(int role, int kind) { return role == VC_RINK ? kind <= K_COR : role == VC_HIGHLIGHTS ? kind >= K_RNK && kind <= K_HOM : kind >= K_WELCOME; }

static void free_rows(void)
{
    for (int i = 0; i < V.n; i++) { free(V.rows[i].text); free(V.rows[i].pcm); }
    free(V.rows);
    V.rows = NULL;
    V.n = 0;
}

/* the folder's clips.csv and the WAVs it names; the rows kept (every clip refused says why, once, in the log) */
static int load(const char *dir)
{
    char path[PATHMAX];
    snprintf(path, sizeof path, "%s/clips.csv", dir);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static char line[LINE_MAX + 2];
    static char fl[12][LINE_MAX / 4];
    static char was[PATHMAX];                               /* (a clip's file as named, when the other extension's was used) */
    int nf, lineno = 0, refused = 0;
    struct row *rows = calloc(ROWS_MAX, sizeof *rows);
    int n = 0;
    if (!rows) { fclose(f); return 0; }
    while (fgets(line, sizeof line, f)) {
        lineno++;
        size_t len = strlen(line);
        if (len >= LINE_MAX && line[len - 1] != '\n') {      /* (a line too long: refused, and the rest of it read past) */
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') {}
            if (lineno == 1) { fprintf(stderr, "New voice clips: %s does not start with clips.csv's columns, the folder is not used\n", path); break; }
            if (!refused++) fprintf(stderr, "New voice clips: %s line %d refused: too long (VOICE_LOG lists every one)\n", path, lineno);
            voiceclips_log("REFUSED line %d: too long", lineno);
            continue;
        }
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
        if (lineno == 1) {
            if (!strncmp(line, "\xEF\xBB\xBF", 3)) memmove(line, line + 3, strlen(line + 3) + 1);
            int ok = csv_fields(line, fl, &nf) && nf == 12;
            for (int i = 0; ok && i < 12; i++) ok = !strcmp(fl[i], columns[i]);
            if (!ok) { fprintf(stderr, "New voice clips: %s does not start with clips.csv's columns, the folder is not used\n", path); break; }
            continue;
        }
        if (!len) continue;
        if (n >= ROWS_MAX) break;
        const char *why = NULL;
        struct row *r = &rows[n];
        memset(r, 0, sizeof *r);
        int role = -1, kind = -1;
        if (!csv_fields(line, fl, &nf) || nf != 12) why = "a bad line";
        else if ((role = role_of(fl[1])) < 0) why = "an unknown role";
        else if ((kind = kind_of(fl[2])) < 0 || !kind_ok(role, kind)) why = "an unknown kind";
        else if (strlen(fl[0]) >= sizeof r->clip || strlen(fl[3]) >= sizeof r->set || strlen(fl[4]) >= sizeof r->team) why = "a name too long";
        else if (!safe_path(fl[10])) why = "a path outside the folder";
        if (!why) {
            snprintf(r->clip, sizeof r->clip, "%s", fl[0]);
            snprintf(r->set, sizeof r->set, "%s", fl[3]);
            snprintf(r->team, sizeof r->team, "%s", fl[4]);
            r->role = (uint8_t)role;
            r->kind = (uint8_t)kind;
            if (kind == K_PLAYER) {                         /* (a player's clip is his: found by his name, never by a number or a line) */
                char *nm = fold_text(fl[7], &why);
                if (nm && !name_parts(nm, r->who, sizeof r->who, r->last, sizeof r->last, &r->first)) why = "a player with no name";
                free(nm);
            }
        }
        if (!why && role == VC_SCOUT && (r->text = fold_text(fl[8], &why)) != NULL) records_dashed(r->text);
        if (!why && r->text && SDL_getenv("VOICE_TEXTS")) printf("voice text %s: %.*s\n", r->clip, (int)strcspn(r->text, "\r"), r->text);   /* (a test: the words as typed) */
        if (!why) {
            if (!join_path(r->path, sizeof r->path, dir, fl[10])) why = "a path too long";
            else if (clip_check(r, role == VC_SCOUT ? SCOUT_RATE : SHORT_RATE, was, sizeof was, &why)) why = NULL;
        }
        if (!why && role != VC_SCOUT && !(r->pcm = clip_read(r))) why = "unreadable";
        if (!why) voiceclips_log("LOADED line %d %s: %s %s%s%s", lineno, r->clip, r->flac ? "flac" : "wav", r->path, was[0] ? " for " : "", was);
        if (why) {
            if (!refused++) fprintf(stderr, "New voice clips: %s line %d (%s) refused: %s (VOICE_LOG lists every one)\n", path, lineno, fl[0], why);
            voiceclips_log("REFUSED line %d %s: %s", lineno, nf > 0 ? fl[0] : "?", why);
            free(r->text);
            r->text = NULL;
            continue;
        }
        n++;
    }
    fclose(f);
    V.refused = refused;
    if (!n) { free(rows); return 0; }
    SDL_LockMutex(V.lock);
    free_rows();
    V.rows = rows;
    V.n = n;
    V.nwant = 0;
    V.scout_bytes = 0;
    snprintf(V.dir, sizeof V.dir, "%s", dir);
    SDL_UnlockMutex(V.lock);
    fprintf(stderr, "New voice clips: %s (%d clips%s)\n", dir, n, refused ? ", some refused" : "");
    return 1;
}

static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }

/* the folder: $NHL94_VOICE_CLIPS, voice-clips/ (or mods/voice-clips/) beside the program or up to three folders below it
 * (as the other files are found), then the same from the working folder (a checkout) */
static int find_in(const char *base, int depth)
{
    static const char *const names[3] = { "voice-clips", "mods/voice-clips", "../mods/voice-clips" };   /* (the last: the program in a checkout's build/) */
    char p[PATHMAX];
    for (int i = 0; i < (depth > 0 ? 3 : 2); i++) {
        snprintf(p, sizeof p, "%s/%s", base, names[i]);
        if (is_dir(p) && load(p)) return 1;
    }
    if (depth <= 0) return 0;
    DIR *d = opendir(base);
    struct dirent *e;
    int ok = 0;
    while (d && !ok && (e = readdir(d))) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, "obj") || !strcmp(e->d_name, "voice-clips")) continue;
        snprintf(p, sizeof p, "%s/%s", base, e->d_name);
        if (is_dir(p)) ok = find_in(p, depth - 1);
    }
    if (d) closedir(d);
    return ok;
}

static int finder(void *base)
{
    const char *env = SDL_getenv("NHL94_VOICE_CLIPS");
    int ok = 0;
    if (SDL_AtomicGet(&V.searched)) { SDL_free(base); return 0; }
    if (env && *env) ok = is_dir(env) && load(env);
    if (!ok) ok = find_in((const char *)base, 3);
    if (!ok) ok = find_in(".", 0);
    if (!ok) fprintf(stderr, "New voice clips: no voice-clips folder found beside the program\n");
    SDL_MemoryBarrierRelease();
    SDL_AtomicSet(&V.found, ok);
    SDL_AtomicSet(&V.searched, 1);
    SDL_free(base);
    return 0;
}

static void init(void)
{
    if (!V.lock) { V.lock = SDL_CreateMutex(); V.log |= SDL_getenv("VOICE_LOG") != NULL; }
}

void voiceclips_start(void)
{
    static int started;
    if (started) return;
    started = 1;
    init();
    char *base = SDL_GetBasePath();
    SDL_Thread *t = SDL_CreateThread(finder, "voiceclips", base ? SDL_strdup(base) : SDL_strdup("."));
    if (base) SDL_free(base);
    if (t) SDL_DetachThread(t);
}

int voiceclips_load_dir(const char *dir)
{
    init();
    if (SDL_getenv("VOICE_LOG") || V.log) V.log = 1;
    int ok = load(dir);
    SDL_AtomicSet(&V.found, ok);
    SDL_AtomicSet(&V.searched, 1);
    return ok;
}

void voiceclips_wait(void) { while (!SDL_AtomicGet(&V.searched)) SDL_Delay(5); }
int voiceclips_searched(void) { return SDL_AtomicGet(&V.searched); }
int voiceclips_found(void) { return SDL_AtomicGet(&V.searched) && SDL_AtomicGet(&V.found); }
void voiceclips_set(int on) { SDL_AtomicSet(&V.on, on ? 1 : 0); }
int voiceclips_on(void) { return SDL_AtomicGet(&V.on) && voiceclips_found(); }
void voiceclips_set_log(int on) { V.log = on; }

/* ---- which clip ---- */
static const char *const modern_sets[3] = { "2025-26 Opening Night", "2025-26 Trade Deadline", "Current" };
static const char *const nations[12] = { "CAN", "USA", "SWE", "FIN", "CZE", "SUI", "GER", "SVK", "LAT", "DEN", "ITA", "FRA" };

static void plain(const struct RosterText *t, char *s, int cap)
{
    int n = (t->s[0] << 8 | t->s[1]) - 2, k = 0;
    for (int i = 0; i < n && k < cap - 1 && t->s[2 + i]; i++) s[k++] = (char)t->s[2 + i];
    while (k && s[k - 1] == ' ') k--;
    s[k] = 0;
}

/* the active roster set, as clips.csv names its sets: by the set's own name (rosters.ini's, or a built-in set's); NULL the
 * cartridge's, the Sega CD's, or one the clips were not made for */
static const char *active_set(void)
{
    const char *dir = rosters_dir(), *name = rosters_name();
    if (!dir || !dir[0] || !strcmp(dir, "@sega-cd")) return NULL;
    if (!strcmp(dir, "@1993-94-opening")) return "1993-94 Opening Night";
    if (!strcmp(dir, "@1993-94-deadline")) return "1993-94 Trade Deadline";
    for (int i = 0; i < 3; i++) if (!strncmp(name, modern_sets[i], strlen(modern_sets[i]))) return modern_sets[i];
    if (!strncmp(name, "2026-27 Current", 15) || !strncmp(name, "26-27 Current", 13)) return "Current";   /* (the Current set's name since
                                                          * 2026-11-30, and 26-27 Current before: its clips are "Current"'s) */
    return NULL;
}

const char *voiceclips_team_set(uint16_t team, char abbr[8])
{
    abbr[0] = 0;
    if (team >= ROSTERS_MAX || team >= rosters.teams) return NULL;
    plain(&rosters_team(team)->abbr, abbr, 8);
    const char *set = active_set();
    if (!set) return NULL;
    if (team >= rosters.playoff_teams)                      /* (the Olympic teams sit past a modern set's playoff teams) */
        for (int i = 0; i < 12; i++) if (!strcmp(abbr, nations[i])) return "2026 Olympics";
    return set;
}

/* row r's set covers set (a team's): its own, "all sets", or "modern sets" for the three modern ones */
static int covers(const struct row *r, const char *set)
{
    if (!strcmp(r->set, "all sets")) return 1;
    if (!set) return 0;
    if (!strcmp(r->set, set)) return 1;
    if (!strcmp(r->set, "modern sets")) for (int i = 0; i < 3; i++) if (!strcmp(set, modern_sets[i])) return 1;
    return 0;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return 0;
    return !*a && !*b;
}

const int16_t *voiceclips_short(int role, const char *clip, const char *set, long *len, const char **file)
{
    if (!voiceclips_found()) return NULL;
    SDL_MemoryBarrierAcquire();
    for (int i = 0; i < V.n; i++) {
        const struct row *r = &V.rows[i];
        if (r->role == role && r->pcm && ieq(r->clip, clip) && covers(r, set)) {
            *len = r->samples;
            if (file) *file = r->path;
            return r->pcm;
        }
    }
    return NULL;
}

/* ---- the scouting report ---- */
static int scout_row(const char *set, const char *team, int kind)
{
    for (int i = 0; i < V.n; i++) {
        const struct row *r = &V.rows[i];
        if (r->role == VC_SCOUT && r->kind == kind && !strcmp(r->team, team) && covers(r, set)) return i;
    }
    return -1;
}

/* the clip that is player name's, of team (abbr) of set: his own row, by his name, never by his number or his line. The
 * same name; else the one row of the team with his first letter and his surname, as the roster set spells it or cut down
 * either way ("Alexnder Mogilny", "Theoren Fleury", "Sandis Ozolinsh" as the cartridge keeps them); -1 none, or two alike */
static int scout_player(const char *set, const char *team, const char *name)
{
    char who[40], last[24], first;
    if (!name_parts(name, who, sizeof who, last, sizeof last, &first)) return -1;
    int alike = -1, n = 0;
    for (int i = 0; i < V.n; i++) {
        const struct row *r = &V.rows[i];
        if (r->role != VC_SCOUT || r->kind != K_PLAYER || strcmp(r->team, team) || !covers(r, set)) continue;
        if (!strcmp(r->who, who)) return i;
        size_t a = strlen(r->last), b = strlen(last);
        if (r->first == first && (a < b ? a : b) >= 4 && (within(r->last, last) || within(last, r->last))) { alike = i; n++; }
    }
    return n == 1 ? alike : -1;
}

static int reader(void *arg)
{
    int gen = (int)(intptr_t)arg;
    for (;;) {
        SDL_LockMutex(V.lock);
        int idx = -1;
        if (gen == V.gen)
            for (int i = 0; i < V.nwant; i++) {
                int k = V.want[i].idx;
                if (k >= 0 && !V.rows[k].pcm && V.scout_bytes + V.rows[k].samples * 2 <= SCOUT_BYTES) { idx = k; break; }
            }
        struct row r = idx >= 0 ? V.rows[idx] : (struct row){ .samples = 0 };
        SDL_UnlockMutex(V.lock);
        if (idx < 0) return 0;
        int16_t *pcm = clip_read(&r);
        SDL_LockMutex(V.lock);
        if (gen == V.gen && !V.rows[idx].pcm && pcm) {
            V.rows[idx].pcm = pcm;
            V.scout_bytes += r.samples * 2;
            SDL_MemoryBarrierRelease();
            SDL_AtomicSet(&V.rows[idx].ready, 1);
            pcm = NULL;
        } else if (!pcm) {
            for (int i = 0; i < V.nwant; i++) if (V.want[i].idx == idx) V.want[i].idx = -1;   /* (unreadable: the disc's) */
        }
        SDL_UnlockMutex(V.lock);
        free(pcm);
    }
}

/* the player of matchup m (1-6) of team tm: GetMatchupPlayer's slot of the first line (read, nothing of the game's changed) */
static const struct RosterPlayer *matchup_player(struct Team *tm, int m)
{
    int8_t slot = (int8_t)rom_ptr(SYM_MatchupLineSlots)[m];
    if (slot < 0 || slot > 7) return NULL;
    const struct RosterTeam *T = rosters_team(tm->tmteam);
    int p = (int8_t)T->lines[0][slot] - 1;
    return p >= 0 && p < T->players && p < RS_ROSTER ? &T->player[p] : NULL;
}

/* (VOICE_COVERAGE=1, headless) the active roster set's matchup players, each with the clip that is his or "none", then the
 * set's player clips that are no player's of their team: on stdout, read nothing of the game's */
void voiceclips_coverage(void)
{
    int have = 0, all = 0, orphans = 0, nseen = 0;
    const char *seen[4];
    static uint8_t used[8192];
    memset(used, 0, sizeof used);
    for (uint16_t t = 0; t < rosters.teams && t < ROSTERS_MAX; t++) {
        char abbr[8];
        const char *set = voiceclips_team_set(t, abbr);
        if (!set) continue;
        int known = 0;
        for (int i = 0; i < nseen; i++) known |= !strcmp(seen[i], set);
        if (!known && nseen < 4) seen[nseen++] = set;
        const struct RosterTeam *T = rosters_team(t);
        for (int m = 1; m <= 6; m++) {
            int8_t slot = (int8_t)rom_ptr(SYM_MatchupLineSlots)[m];
            int p = slot >= 0 && slot <= 7 ? (int8_t)T->lines[0][slot] - 1 : -1;
            if (p < 0 || p >= T->players || p >= RS_ROSTER) continue;
            char name[RS_TEXT];
            plain(&T->player[p].name, name, sizeof name);
            int k = scout_player(set, abbr, name);
            all++;
            have += k >= 0;
            printf("voice coverage %s %s %s: %s\n", set, abbr, name, k >= 0 ? V.rows[k].clip : "none");
        }
        for (int p = 0; p < T->players && p < RS_ROSTER; p++) {          /* (every player of the team: whose clips these are) */
            char name[RS_TEXT];
            plain(&T->player[p].name, name, sizeof name);
            int k = scout_player(set, abbr, name);
            if (k >= 0 && k < (int)sizeof used) used[k] = 1;
        }
    }
    for (int i = 0; i < V.n && i < (int)sizeof used; i++) {
        int mine = 0;
        for (int k = 0; k < nseen; k++) mine |= covers(&V.rows[i], seen[k]);
        if (V.rows[i].role == VC_SCOUT && V.rows[i].kind == K_PLAYER && mine && !used[i]) {
            orphans++;
            printf("voice coverage orphan %s %s %s\n", V.rows[i].set, V.rows[i].team, V.rows[i].clip);
        }
    }
    printf("voice coverage: %d of %d matchup players have their own clip; %d clips of this set are no player's on their team\n", have, all, orphans);
}

void voiceclips_scout_begin(int disc)
{
    if (!V.lock) return;
    SDL_LockMutex(V.lock);
    V.gen++;
    for (int i = 0; i < V.n; i++)                           /* (the last report's clips let go) */
        if (V.rows[i].role == VC_SCOUT && V.rows[i].pcm) { SDL_AtomicSet(&V.rows[i].ready, 0); free(V.rows[i].pcm); V.rows[i].pcm = NULL; }
    V.scout_bytes = 0;
    V.nwant = 0;
    if (!disc || !voiceclips_on()) { SDL_UnlockMutex(V.lock); return; }
    char abbr[2][8];
    struct Team *side[2] = { team_struct(0), team_struct(1) };
    const char *set[2] = { voiceclips_team_set(side[0]->tmteam, abbr[0]), voiceclips_team_set(side[1]->tmteam, abbr[1]) };
    uint16_t art[2] = { rosters_art(side[0]->tmteam), rosters_art(side[1]->tmteam) };
    if (set[0] || set[1]) {                                 /* (the cartridge's own teams: the disc's report, as it is) */
        static const uint8_t pos[6] = { 1, 5, 6, 3, 2, 4 };   /* (src/scout.c's: the disc's paragraph of each matchup's player) */
        int p[2] = { art[0] * 7 + 0x26, art[1] * 7 + 0x26 };
        /* (a set of today's teams: the disc's paragraph would be about a 1993-94 player, so with no clip nothing is said, Abdul;
         *  the 1993-94 sets' own players are the disc's, so theirs stays) */
        int modern[2] = { set[0] && strncmp(set[0], "1993-94", 7), set[1] && strncmp(set[1], "1993-94", 7) };
        #define WANT(nn, ix, sl) do { V.want[V.nwant].n = (nn); V.want[V.nwant].idx = (ix); V.want[V.nwant].used = 0; V.want[V.nwant].silent = (sl); V.nwant++; } while (0)
        WANT(0x1A, set[0] ? scout_row(set[0], abbr[0], K_WELCOME) : -1, modern[0]);
        WANT(p[0], set[0] ? scout_row(set[0], abbr[0], K_TEAM) : -1, modern[0]);
        WANT(p[1], set[1] ? scout_row(set[1], abbr[1], K_TEAM) : -1, modern[1]);
        for (int i = 0; i < 6; i++)
            for (int s = 0; s < 2; s++) {
                const struct RosterPlayer *pl = set[s] ? matchup_player(side[s], i + 1) : NULL;
                char name[RS_TEXT];
                if (pl) plain(&pl->name, name, sizeof name);
                WANT(p[s] + pos[i], pl ? scout_player(set[s], abbr[s], name) : -1, modern[s]);
            }
        #undef WANT
    }
    int gen = V.gen, any = 0;
    for (int i = 0; i < V.nwant; i++) any |= V.want[i].idx >= 0;
    SDL_UnlockMutex(V.lock);
    for (int i = 0; i < V.nwant; i++)
        if (V.want[i].idx < 0) voiceclips_log("MISSING scouting-host paragraph %02X (%s)", V.want[i].n, i == 0 ? "welcome" : i < 3 ? "team" : "player");
    if (any) {
        SDL_Thread *t = SDL_CreateThread(reader, "voiceclips-read", (void *)(intptr_t)gen);
        if (t) SDL_DetachThread(t);
    }
}

int voiceclips_scout_paragraph(int n)
{
    if (!voiceclips_on() || !V.nwant) return -1;
    SDL_LockMutex(V.lock);
    int idx = -1, at = -1;
    for (int i = 0; i < V.nwant; i++)                       /* (the next one with this number: the two teams may share the art's) */
        if (!V.want[i].used && V.want[i].n == n) { at = i; break; }
    if (at >= 0) {
        V.want[at].used = 1;
        int k = V.want[at].idx;
        if (k >= 0 && SDL_AtomicGet(&V.rows[k].ready)) idx = k;
        else if (k >= 0) voiceclips_log("MISSING scouting-host %s (not read yet: %s)", V.rows[k].clip, V.want[at].silent ? "nothing said" : "the disc's");
        if (idx < 0 && V.want[at].silent) {
            idx = VC_SILENT;
            voiceclips_log("scouting-host paragraph %02X: no clip, nothing said", n);
        }
    }
    SDL_UnlockMutex(V.lock);
    if (idx >= 0) voiceclips_log("scouting-host %s %s %.2f s", V.rows[idx].clip, V.rows[idx].path, (double)V.rows[idx].samples / SCOUT_RATE);
    return idx;
}

int16_t *voiceclips_scout_copy(int idx, long *len)
{
    int16_t *c = NULL;
    if (idx < 0 || !V.lock) return NULL;
    SDL_LockMutex(V.lock);
    if (idx < V.n && SDL_AtomicGet(&V.rows[idx].ready) && V.rows[idx].pcm && (c = SDL_malloc((size_t)V.rows[idx].samples * sizeof *c))) {
        memcpy(c, V.rows[idx].pcm, (size_t)V.rows[idx].samples * sizeof *c);
        *len = V.rows[idx].samples;
    }
    SDL_UnlockMutex(V.lock);
    return c;
}

int voiceclips_scout_frames(int idx)
{
    if (idx == VC_SILENT) return VC_SILENT_FRAMES;
    return idx < 0 || idx >= V.n ? 0 : (int)((V.rows[idx].samples * 60 + SCOUT_RATE - 1) / SCOUT_RATE);
}

const uint8_t *voiceclips_scout_text(int idx) { if (idx == VC_SILENT) return (const uint8_t *)"\r\n"; return idx < 0 || idx >= V.n ? NULL : (const uint8_t *)V.rows[idx].text; }

/* ---- --voice-verify (headless): every file of the folder's pcm_sha256.csv decoded in full, its samples' SHA-256 compared ---- */
struct sha256 { uint32_t h[8]; uint8_t b[64]; uint64_t len; };
static const uint32_t sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))
static void sha_block(struct sha256 *c, const uint8_t *p)
{
    uint32_t w[64], a[8];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3, s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10;
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    memcpy(a, c->h, sizeof a);
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = a[7] + (ROR(a[4], 6) ^ ROR(a[4], 11) ^ ROR(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + sha_k[i] + w[i];
        uint32_t t2 = (ROR(a[0], 2) ^ ROR(a[0], 13) ^ ROR(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
        memmove(a + 1, a, 7 * sizeof a[0]);
        a[4] += t1;
        a[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) c->h[i] += a[i];
}
static void sha_init(struct sha256 *c)
{
    static const uint32_t h0[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(c->h, h0, sizeof h0);
    c->len = 0;
}
static void sha_add(struct sha256 *c, const uint8_t *p, size_t n)
{
    while (n--) {
        c->b[c->len++ % 64] = *p++;
        if (c->len % 64 == 0) sha_block(c, c->b);
    }
}
static void sha_hex(struct sha256 *c, char out[65])
{
    uint64_t bits = c->len * 8;
    uint8_t pad = 0x80, z = 0, l[8];
    sha_add(c, &pad, 1);
    while (c->len % 64 != 56) sha_add(c, &z, 1);
    for (int i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_add(c, l, 8);
    for (int i = 0; i < 8; i++) snprintf(out + 8 * i, 9, "%08x", (unsigned)c->h[i]);
}

int voiceclips_verify(const char *csv)
{
    FILE *f = fopen(csv, "rb");
    if (!f) { fprintf(stderr, "--voice-verify: %s: no file\n", csv); return 2; }
    if (!V.n) { fprintf(stderr, "--voice-verify: no clips read (--voice-clips DIR first)\n"); fclose(f); return 2; }
    static char line[LINE_MAX + 2];
    static char fl[12][LINE_MAX / 4];
    int nf = 0, lineno = 0, files = 0, bad = 0;
    while (fgets(line, sizeof line, f)) {
        if (++lineno == 1) continue;                        /* (file,rate,frames,pcm sha256,wav bytes,flac bytes) */
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        const char *why = NULL;
        long rate = 0, frames = 0;
        if (!csv_fields(line, fl, &nf) || nf != 6) why = "a bad line";
        else if (!safe_path(fl[0])) why = "a path outside the folder";
        else if ((rate = strtol(fl[1], NULL, 10)) <= 0 || (frames = strtol(fl[2], NULL, 10)) <= 0 || strlen(fl[3]) != 64) why = "a bad line";
        static struct row r;
        memset(&r, 0, sizeof r);
        static char was[PATHMAX];
        char hex[65] = "";
        if (!why) {
            if (!join_path(r.path, sizeof r.path, V.dir, fl[0])) why = "a path too long";
            else if (clip_check(&r, (unsigned)rate, was, sizeof was, &why)) why = NULL;
        }
        int16_t *pcm = why ? NULL : clip_read(&r);
        if (!why && !pcm) why = "unreadable";
        if (pcm) {
            struct sha256 c;
            sha_init(&c);
            for (long i = 0; i < r.samples; i++) { uint8_t b[2] = { (uint8_t)pcm[i], (uint8_t)((uint16_t)pcm[i] >> 8) }; sha_add(&c, b, 2); }
            sha_hex(&c, hex);
            free(pcm);
            printf("VOICE VERIFY %s %ld %ld %s %s\n", fl[0], rate, r.samples, hex, r.flac ? "flac" : "wav");
            if (r.samples != frames) why = "a different length";
            else if (strcmp(hex, fl[3])) why = "different samples";
        }
        files++;
        if (why) { bad++; printf("VOICE VERIFY MISMATCH line %d %s: %s\n", lineno, nf > 0 ? fl[0] : "?", why); }
    }
    fclose(f);
    printf("voice verify: %d files, %d mismatched; %d rows read, %d refused\n", files, bad, V.n, V.refused);
    return bad || V.refused || !files ? 1 : 0;
}
