# SDF ray-marcher: original low red sports pursuit car with a roof siren, for the HOME icon/banner.
import sys, numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
def length(v): return np.sqrt((v*v).sum(-1))
def rbox(p, c, b, r):
    q = np.abs(p - c) - b
    return length(np.maximum(q, 0)) + np.minimum(np.max(q, -1), 0) - r
def ell(p, c, r):
    q = (p - c) / r; k0 = length(q); k1 = length(q / r)
    return k0 * (k0 - 1.0) / np.maximum(k1, 1e-6)
def smin(a, b, k):
    h = np.clip(0.5 + 0.5*(b-a)/k, 0, 1); return b*(1-h) + a*h - k*h*(1-h)
def cyl_x(p, c, r, hw):
    q = p - c
    d2 = np.stack([np.sqrt(q[...,1]**2 + q[...,2]**2) - r, np.abs(q[...,0]) - hw], -1)
    return np.minimum(np.maximum(d2[...,0], d2[...,1]), 0) + length(np.maximum(d2, 0))
WHEELS = [(-0.86, 0.34, 1.25), (0.86, 0.34, 1.25), (-0.88, 0.36, -1.25), (0.88, 0.36, -1.25)]
def body(p):
    # low wedge: lower slab + tapered nose + cabin bubble + rear wing
    d = rbox(p, np.array([0, 0.55, 0.0]), np.array([0.86, 0.18, 2.0]), 0.12)
    nose = p[...,1] - (0.80 - 0.16*np.clip((p[...,2]-0.3)/1.7, 0, 1))
    d = np.maximum(d, nose)
    d = smin(d, ell(p, np.array([0, 0.86, -0.25]), np.array([0.62, 0.34, 1.05])), 0.18)
    for x in (-0.82, 0.82):
        d = smin(d, ell(p, np.array([x, 0.58, -1.25]), np.array([0.22, 0.30, 0.55])), 0.1)
    wing = rbox(p, np.array([0, 1.05, -1.85]), np.array([0.85, 0.03, 0.18]), 0.02)
    for x in (-0.6, 0.6): wing = np.minimum(wing, rbox(p, np.array([x, 0.88, -1.82]), np.array([0.04, 0.16, 0.08]), 0.01))
    d = np.minimum(d, wing)
    return np.maximum(d, -(p[...,1] - 0.28))
def wheels(p):
    d = np.full(p.shape[:-1], 1e9)
    for w in WHEELS: d = np.minimum(d, cyl_x(p, np.array(w), 0.34, 0.16))
    return d
def siren(p):
    return rbox(p, np.array([0, 1.25, -0.2]), np.array([0.42, 0.05, 0.1]), 0.04)
def scene(p):
    b, w, s = body(p), wheels(p), siren(p)
    d = np.minimum(np.minimum(b, w), s)
    mat = np.where(d == b, 1, np.where(d == w, 2, 3))
    return d, mat
def normal(p):
    e = 1e-3; n = np.zeros_like(p)
    for i in range(3):
        o = np.zeros(3); o[i] = e; n[...,i] = scene(p+o)[0] - scene(p-o)[0]
    return n / np.maximum(length(n)[...,None], 1e-9)
def render(W, H, eye, target, fov, bgtop, bgbot):
    eye = np.array(eye, float); target = np.array(target, float)
    f = target - eye; f /= np.linalg.norm(f)
    r = np.cross(f, [0,1,0]); r /= np.linalg.norm(r); u = np.cross(r, f)
    ys, xs = np.mgrid[0:H, 0:W]
    sx = (xs + 0.5 - W/2) / H * fov; sy = -(ys + 0.5 - H/2) / H * fov
    rd = f + sx[...,None]*r + sy[...,None]*u; rd /= length(rd)[...,None]
    ro = np.broadcast_to(eye, rd.shape).copy()
    t = np.zeros((H, W)); hit = np.zeros((H, W), bool)
    for _ in range(120):
        p = ro + rd*t[...,None]; d, _m = scene(p)
        hit |= d < 1e-3; t = np.where(hit, t, np.minimum(t + d*0.9, 40))
    p = ro + rd*t[...,None]; _, mat = scene(p); n = normal(p)
    L = np.array([0.45, 0.85, 0.55]); L /= np.linalg.norm(L)
    diff = np.clip((n*L).sum(-1), 0, 1)
    v = -rd; hv = L + v; hv /= length(hv)[...,None]
    spec = np.clip((n*hv).sum(-1), 0, 1)**50
    fres = 0.04 + 0.96*(1 - np.clip((n*v).sum(-1), 0, 1))**5
    refl = np.where(((rd - 2*(rd*n).sum(-1)[...,None]*n)[...,1] > 0)[...,None], np.array([0.6,0.75,1.0]), np.array([0.25,0.25,0.3]))
    red = np.array([0.85, 0.05, 0.05])
    glass = (mat == 1) & (p[...,1] > 0.82) & (p[...,1] < 1.18) & (np.abs(p[...,2] + 0.25) < 0.95)
    lights = (mat == 1) & (p[...,2] > 1.9) & (np.abs(np.abs(p[...,0]) - 0.6) < 0.18) & (p[...,1] > 0.5)
    base = np.where(glass[...,None], np.array([0.06,0.08,0.14]), red)
    base = np.where(lights[...,None], np.array([1.0,0.95,0.8]), base)
    paint = base*(0.25 + 0.15*n[...,1:2] + 0.8*diff[...,None]) + spec[...,None]*0.9 + refl*fres[...,None]*np.where(glass[...,None], 0.8, 0.4)
    tyre = np.array([0.05,0.05,0.06])*(0.4+diff[...,None]) + spec[...,None]*0.1
    hub = (mat == 2) & (np.abs(n[...,0]) > 0.9)
    rimr = np.full((H, W), 99.0)
    for w in WHEELS:
        rr = np.sqrt((p[...,1]-w[1])**2 + (p[...,2]-w[2])**2); rimr = np.minimum(rimr, np.where(np.abs(p[...,0]-w[0]) < 0.3, rr, 99))
    tyre = np.where((hub & (rimr < 0.22))[...,None], np.array([0.8,0.82,0.86])*(0.4+0.7*diff[...,None]) + spec[...,None], tyre)
    sir = np.where((p[...,0] < 0)[...,None], np.array([0.2,0.45,1.0]), np.array([1.0,0.15,0.1]))*(0.7+0.5*diff[...,None]) + spec[...,None]
    col = np.where((mat == 1)[...,None], paint, np.where((mat == 2)[...,None], tyre, sir))
    k = (ys / (H-1))[...,None]
    bg = np.array(bgtop)*(1-k) + np.array(bgbot)*k
    col = np.where(hit[...,None], col, bg)
    col = np.clip(col, 0, 1) ** (1/1.5)
    a = hit.astype(float)
    return Image.fromarray((col*255).astype(np.uint8)), Image.fromarray((a*255).astype(np.uint8))
def glow(img, alpha, color, rad):
    g = alpha.filter(ImageFilter.GaussianBlur(rad))
    layer = Image.new('RGB', img.size, color)
    return Image.composite(layer, img, g.point(lambda v: int(v*0.6)))
out = sys.argv[1]
# icon 48x48 (render 4x and downsample)
im, a = render(192, 192, (3.9, 2.7, 4.4), (-0.45, 0.6, 0.5), 0.9, (0.08,0.10,0.28), (0.55,0.10,0.12))
d = ImageDraw.Draw(im)
im = im.resize((48, 48), Image.LANCZOS)
im.save(out + '/icon.png')
# banner 256x128: car at left, title at right
im, a = render(512, 256, (4.2, 2.0, 4.0), (1.3, 0.75, -1.3), 0.92, (0.05,0.07,0.22), (0.62,0.12,0.12))
im = im.resize((256, 128), Image.LANCZOS)
d = ImageDraw.Draw(im)
fb = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', 24)
fs = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', 34)
def outlined(xy, text, font, fill):
    x, y = xy
    for dx in (-2, -1, 0, 1, 2):
        for dy in (-2, -1, 0, 1, 2):
            d.text((x+dx, y+dy), text, font=font, fill=(10, 10, 30))
    d.text(xy, text, font=font, fill=fill)
outlined((150, 14), 'CHASE', fb, (255, 255, 255))
outlined((142, 42), 'H.Q.', fs, (255, 220, 60))
outlined((174, 80), 'II', fs, (255, 220, 60))
im.save(out + '/banner.png')
