/* The one FLAC decoder the port uses: dr_flac (ext/dr_flac, unmodified), for the new voice clips (native/voiceclips.c) only. Its
 * own translation unit, native/flacdec.c, so the repo's warning flags stay off third-party code; not in make VANILLA=1. */
#pragma once
#include <stdint.h>

typedef struct flacdec flacdec;

/* the file's STREAMINFO: 0 when it is not a FLAC stream dr_flac can open (its frames are read later, by flacdec_read) */
flacdec *flacdec_open(const char *path, unsigned *rate, unsigned *channels, unsigned *bits, uint64_t *frames);
/* up to n frames as 16-bit samples (dr_flac checks each frame's CRC: a bad frame is not given); the frames read */
uint64_t flacdec_read(flacdec *d, int16_t *pcm, uint64_t n);
void flacdec_close(flacdec *d);
