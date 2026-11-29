/* NHL 95 PC's anthem skater (its frame 369, a skater standing on his line facing the camera, his crest showing) backported to
 * NHL 94 Genesis colours: EA-NHL-Tools NHL-exclusive-sprites-PC-colors/pc_to_genesis_backport/idx/pc_369_g94idx.png (abdulahmad,
 * StaticEck, chaos, McMarkis (Mhopkinsinc), Drezz; thanks to smozoma and kingraph). Each character is the pixel's colour in the
 * team's sprite palette (1-15, the cartridge's jersey numbers), 0 clear. Generated; the select-sides screen draws it (frontend.c). */
#define SIDES_ANTHEM_W 20
#define SIDES_ANTHEM_H 36
static const char sides_anthem[SIDES_ANTHEM_H][SIDES_ANTHEM_W + 1] = {
    "000000000ccc00000000",
    "00000000ccccd0000000",
    "00000000bbbdd0000000",
    "00000000b777d0000000",
    "000000007d6d70000000",
    "0000e000776770000000",
    "0000e00aa777aaa00000",
    "0000e08aa777aaa80000",
    "0000ecc999e9999bb000",
    "0000ebcbbbbbcccbc000",
    "00009cccbccccbcbcb00",
    "000099bbcccccbdb9a00",
    "0000998dbccccbda9900",
    "0000caddbccccbdda800",
    "0000c98bbbbbbbdd9b00",
    "0000ccb3b999884bcb00",
    "0000cb439999984bcb00",
    "0000cb444454453bbb00",
    "00002224444445422200",
    "00002224440444422200",
    "000022e5440445422200",
    "000004e4440345540000",
    "000004e4440345440000",
    "00000b4e4b0b344b0000",
    "00000cbebb0bbbbb0000",
    "000000bea808c9b00000",
    "000000aea000aaa00000",
    "000000ce20002bb00000",
    "0000002e200022200000",
    "00000222e00022220000",
    "000ff222ef0f2222ff00",
    "00f0ff11e6fff11f6f00",
    "000000ffeef6fffff0f0",
    "00000000f2eff0ff0000",
    "000000000eee00000000",
    "0000000000ee00000000"
};
