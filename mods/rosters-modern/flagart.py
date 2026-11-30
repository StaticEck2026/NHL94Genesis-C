"""The Olympic flags drawn for the game's pixels (Abdul 2026-11-30: "this us flag looks rough").

Every flag is 39 x 26 (3:2, as before: Abdul 2026-11-29) in a 1-pixel grey frame, centred in the 48 x 48 logo. 26 rows is 13 x 2,
so the US flag's 13 stripes are 2 pixels each; its canton is drawn by hand (a solid navy field and a regular pattern of white
dots), as 50 stars cannot be drawn in 16 x 14 pixels. Flat flags (bands, crosses) are drawn crisp: each pixel takes the flag's
colour that covers most of it, so no band edge is a smear. Canada's leaf and the Czech and Slovak flags' diagonals and arms keep
their anti-aliasing. Written in full colour (olympics/logos/rgba, as logos.rgba: new art is not limited to the Genesis's
colours) and as the indexed logo (olympics/logos) the game falls back to."""
import os, io, numpy as np, cairosvg
from PIL import Image
import logos

HERE = os.path.dirname(os.path.abspath(__file__))
S, FW, FH = 48, 39, 26
FRAME = (116, 116, 116)
AA = {'CAN', 'CZE', 'SVK'}                                  # (curves and diagonals: anti-aliased)

def usa():
    red, white, navy = (0xB3, 0x19, 0x42), (255, 255, 255), (0x0A, 0x31, 0x61)
    a = np.zeros((FH, FW, 3), np.uint8)
    for y in range(FH): a[y] = red if (y // 2) % 2 == 0 else white
    cw, ch = 17, 14                                         # (7 stripes tall; 17 wide so the dots sit centred)
    a[:ch, :cw] = navy
    for r, y in enumerate((1, 3, 5, 7, 9, 11)):              # (6 rows: 4 and 3 dots, offset, as the flag's rows of 6 and 5)
        for x in ((2, 6, 10, 14) if r % 2 == 0 else (4, 8, 12)): a[y, x] = white
    return a

NORDIC = {   # (background, cross, the cross's left and top edges and its width in pixels: drawn by hand, every arm as wide)
    'FIN': ((255, 255, 255), (0x00, 0x2F, 0x6C), 11, 10, 6),
    'SWE': ((0x00, 0x52, 0x93), (0xFE, 0xCB, 0x00), 12, 10, 6),
    'DEN': ((0xC8, 0x10, 0x2E), (255, 255, 255), 12, 11, 4),
}

def nordic(abbr):
    bg, cr, x, y, w = NORDIC[abbr]
    a = np.zeros((FH, FW, 3), np.uint8); a[:] = bg
    a[y:y + w, :] = cr; a[:, x:x + w] = cr
    return a

def render(svg, k=8):
    """the flag fitted undistorted into FW x FH, its edges carried on to fill it (as logos.flag), k times over: RGB"""
    png = cairosvg.svg2png(bytestring=svg, output_width=1600); im = Image.open(io.BytesIO(png)).convert('RGB')
    w, h = im.size; s = min(FW * k / w, FH * k / h)
    fit = np.asarray(im.resize((max(1, round(w * s)), max(1, round(h * s))), Image.LANCZOS))
    py = FH * k - fit.shape[0]; px = FW * k - fit.shape[1]
    return np.pad(fit, ((py // 2, py - py // 2), (px // 2, px - px // 2), (0, 0)), mode='edge')

def crisp(big, k=8):
    """each pixel the flag's colour covering most of it (the flag's colours: those covering a fiftieth of it or more)"""
    q = big.reshape(-1, 3).astype(int)
    cols, n = np.unique(q, axis=0, return_counts=True)
    pal = cols[n > q.shape[0] / 50]
    idx = (((q[:, None] - pal[None]) ** 2).sum(-1)).argmin(1).reshape(FH, k, FW, k)
    out = np.zeros((FH, FW, 3), np.uint8)
    for y in range(FH):
        for x in range(FW):
            out[y, x] = pal[np.bincount(idx[y, :, x, :].ravel()).argmax()]
    return out

def smooth(big, k=8):
    a = logos.lin(big).reshape(FH, k, FW, k, 3).mean((1, 3))
    return logos.unlin(a).round().astype(np.uint8)

def flag(abbr):
    if abbr == 'USA': f = usa()
    elif abbr in NORDIC: f = nordic(abbr)
    else:
        big = render(open(f'{HERE}/olympics/svg/{abbr}.svg', 'rb').read())
        f = smooth(big) if abbr in AA else crisp(big)
    rgba = np.zeros((S, S, 4), np.uint8); y0 = (S - FH) // 2; x0 = (S - FW) // 2
    rgba[y0 - 1:y0 + FH + 1, x0 - 1:x0 + FW + 1] = FRAME + (255,)
    rgba[y0:y0 + FH, x0:x0 + FW, :3] = f; rgba[y0:y0 + FH, x0:x0 + FW, 3] = 255
    on_white = np.full((S, S, 3), 255.0); on_white[rgba[..., 3] > 0] = rgba[rgba[..., 3] > 0, :3]
    return Image.fromarray(rgba, 'RGBA'), logos.indexed(on_white, 5)

if __name__ == '__main__':
    os.makedirs(f'{HERE}/olympics/logos/rgba', exist_ok=True)
    for f in sorted(os.listdir(f'{HERE}/olympics/svg')):
        a = f[:3]; rgba, ix = flag(a)
        rgba.save(f'{HERE}/olympics/logos/rgba/{a}.png'); ix.save(f'{HERE}/olympics/logos/{a}.png'); print(a)
