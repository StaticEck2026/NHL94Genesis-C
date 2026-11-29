/* dr_flac, compiled here and nowhere else (native/flacdec.h). The Makefile builds this file with -isystem ext/dr_flac, so the
 * repo's -Werror and warning flags do not reach the third-party header. Ogg-FLAC is left out; the frames' CRC checks stay on. */
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_OGG
#include <dr_flac.h>
#include "flacdec.h"

flacdec *flacdec_open(const char *path, unsigned *rate, unsigned *channels, unsigned *bits, uint64_t *frames)
{
    drflac *f = drflac_open_file(path, NULL);
    if (!f) return 0;
    *rate = f->sampleRate;
    *channels = f->channels;
    *bits = f->bitsPerSample;
    *frames = f->totalPCMFrameCount;
    return (flacdec *)f;
}

uint64_t flacdec_read(flacdec *d, int16_t *pcm, uint64_t n)
{
    return d ? drflac_read_pcm_frames_s16((drflac *)d, n, pcm) : 0;
}

void flacdec_close(flacdec *d)
{
    if (d) drflac_close((drflac *)d);
}
