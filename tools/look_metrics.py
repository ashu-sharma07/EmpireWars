import sys, math, colorsys
from PIL import Image, ImageFilter, ImageChops

def srgb_to_lin(c):
    c = c / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
def lin_to_srgb(c):
    c = max(0.0, min(1.0, c))
    return 255 * (12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055)
def rgb_to_lab(rgb):
    r, g, b = [srgb_to_lin(v) for v in rgb]
    x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047
    y = (0.2126 * r + 0.7152 * g + 0.0722 * b)
    z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883
    f = lambda t: t ** (1 / 3) if t > 0.008856 else 7.787 * t + 16 / 116
    fx, fy, fz = f(x), f(y), f(z)
    return (116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz))
def dE(a, b):
    la, lb = rgb_to_lab(a), rgb_to_lab(b)
    return math.sqrt(sum((p - q) ** 2 for p, q in zip(la, lb)))
# Machado et al. 2009, severity 1.0 (linear RGB)
CVD = {
    'protanopia':   [[0.152286, 1.052583, -0.204868], [0.114503, 0.786281, 0.099216], [-0.003882, -0.048116, 1.051998]],
    'deuteranopia': [[0.367322, 0.860646, -0.227968], [0.280085, 0.672501, 0.047413], [-0.011820, 0.042940, 0.968881]],
    'tritanopia':   [[1.255528, -0.076749, -0.178779], [-0.078411, 0.930809, 0.147602], [0.004733, 0.691367, 0.303900]],
}
def simulate(rgb, m):
    lin = [srgb_to_lin(v) for v in rgb]
    out = [sum(m[i][j] * lin[j] for j in range(3)) for i in range(3)]
    return tuple(lin_to_srgb(v) for v in out)

def analyse(path, map_w):
    im = Image.open(path).convert('RGB')
    im = im.crop((0, 0, map_w, im.size[1]))
    im = im.resize((im.size[0] // 2, im.size[1] // 2), Image.BILINEAR)
    g = im.convert('L')
    edges = g.filter(ImageFilter.FIND_EDGES)
    ed = list(edges.getdata())
    edge_mean = sum(ed) / len(ed)
    edge_share = sum(1 for v in ed if v > 36) / len(ed)
    hf = ImageChops.difference(g, g.filter(ImageFilter.GaussianBlur(4)))
    hfd = list(hf.getdata())
    hf_mean = sum(hfd) / len(hfd)
    px = list(im.getdata())
    sat_sum = 0; hi_sat = 0
    fire = [0, 0, 0, 0]; water = [0, 0, 0, 0]
    for r, gg, b in px:
        h, s, v = colorsys.rgb_to_hsv(r / 255, gg / 255, b / 255)
        sat_sum += s
        if s > 0.7 and v > 0.5: hi_sat += 1
        hd = h * 360
        if s > 0.25 and v > 0.12:
            if hd < 45 or hd > 335:
                fire[0] += r; fire[1] += gg; fire[2] += b; fire[3] += 1
            elif 185 < hd < 260:
                water[0] += r; water[1] += gg; water[2] += b; water[3] += 1
    fm = tuple(fire[i] / max(1, fire[3]) for i in range(3)); wm = tuple(water[i] / max(1, water[3]) for i in range(3))
    res = dict(edge_mean=edge_mean, edge_share=edge_share * 100, hf=hf_mean, sat=sat_sum / len(px) * 100, hisat=hi_sat / len(px) * 100,
               fire=fm, water=wm, fire_share=fire[3] / len(px) * 100, water_share=water[3] / len(px) * 100)
    res['team_dE'] = dE(fm, wm)
    res['team_dL'] = abs(rgb_to_lab(fm)[0] - rgb_to_lab(wm)[0])
    for name, m in CVD.items():
        res['dE_' + name] = dE(simulate(fm, m), simulate(wm, m))
    return res

if __name__ == '__main__':
    path = sys.argv[1]; map_w = int(sys.argv[2])
    r = analyse(path, map_w)
    print("%-26s edge density %5.2f | strong-edge pixels %5.1f%% | high-frequency noise %5.2f | mean saturation %4.1f%% | vivid pixels %4.1f%%" % (path.split('/')[-1], r['edge_mean'], r['edge_share'], r['hf'], r['sat'], r['hisat']))
    print("    ground colours  fire (%3d,%3d,%3d)  water (%3d,%3d,%3d) | team difference dE %.0f, lightness difference %.0f" % (*[int(v) for v in r['fire']], *[int(v) for v in r['water']], r['team_dE'], r['team_dL']))
    print("    as seen with colour blindness: protan dE %.0f | deutan dE %.0f | tritan dE %.0f" % (r['dE_protanopia'], r['dE_deuteranopia'], r['dE_tritanopia']))
