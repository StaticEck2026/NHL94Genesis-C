"""WAV -> FLAC (lossless, ffmpeg's flac at compression level 12), every file checked two ways before its WAV is removed:
  1. the PCM decoded by ffmpeg (s16le) is byte for byte the WAV's data chunk;
  2. the PCM decoded by libsndfile (a different decoder) is the same, with the same rate and channel count."""
import sys, os, subprocess, wave, hashlib, json, glob
from multiprocessing import Pool
import numpy as np, soundfile as sf
ROOT = sys.argv[1]
def conv(p):
    out = p[:-4] + ".flac"
    w = wave.open(p); ch, rate, sw, n = w.getnchannels(), w.getframerate(), w.getsampwidth(), w.getnframes(); pcm = w.readframes(n); w.close()
    if sw != 2 or ch != 1: return p, "not s16 mono"
    r = subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", p, "-map_metadata", "-1", "-fflags", "+bitexact", "-c:a", "flac", "-compression_level", "12", out], capture_output=True)
    if r.returncode: return p, "ffmpeg: " + r.stderr.decode()[:200]
    d = subprocess.run(["ffmpeg", "-v", "error", "-i", out, "-f", "s16le", "-"], capture_output=True)
    if d.returncode or d.stdout != pcm: return p, "ffmpeg decode differs"
    x, sr = sf.read(out, dtype="int16", always_2d=True); info = sf.info(out)
    if x.shape[1] != 1 or sr != rate or info.format != "FLAC" or info.subtype != "PCM_16" or x.tobytes() != pcm or len(x) != n: return p, "libsndfile decode differs"
    return p, dict(rate=rate, frames=n, wav=os.path.getsize(p), flac=os.path.getsize(out), sha=hashlib.sha256(pcm).hexdigest())
if __name__ == "__main__":
    files = sorted(glob.glob(f"{ROOT}/**/*.wav", recursive=True))
    res = {}
    with Pool(8) as pool:
        for i, (p, r) in enumerate(pool.imap_unordered(conv, files, 4)):
            res[p] = r
            if i % 200 == 0: print(i, flush=True)
    bad = {p: r for p, r in res.items() if isinstance(r, str)}
    json.dump(res, open(sys.argv[2], "w"), indent=0)
    ok = [r for r in res.values() if isinstance(r, dict)]
    print(len(files), "wavs;", len(ok), "verified;", len(bad), "failed"); print(bad)
    print("bytes: wav", sum(r["wav"] for r in ok), "flac", sum(r["flac"] for r in ok))
