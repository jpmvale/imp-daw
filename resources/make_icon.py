from PIL import Image, ImageDraw, ImageFilter
import math, sys
S = 2048
img = Image.new("RGBA", (S, S), (0,0,0,0))
# Squircle background with a vertical gradient (Apple grid: 824/1024 content)
pad = int(S * 100 / 1024)
size = S - 2 * pad
grad = Image.new("RGBA", (S, S))
top, bot = (255, 154, 77), (240, 78, 48)
gd = ImageDraw.Draw(grad)
for y in range(S):
    t = y / S
    gd.line([(0, y), (S, y)], fill=tuple(int(top[i] + (bot[i]-top[i]) * t) for i in range(3)) + (255,))
mask = Image.new("L", (S, S), 0)
md = ImageDraw.Draw(mask)
# superellipse
n = 5.0
pts = []
cx = cy = S / 2
r = size / 2
for i in range(720):
    a = 2 * math.pi * i / 720
    c, s = math.cos(a), math.sin(a)
    x = cx + r * math.copysign(abs(c) ** (2 / n), c)
    y = cy + r * math.copysign(abs(s) ** (2 / n), s)
    pts.append((x, y))
md.polygon(pts, fill=255)
# soft shadow
shadow = Image.new("RGBA", (S, S), (0,0,0,0))
sd = ImageDraw.Draw(shadow)
sd.polygon([(x, y + 24) for x, y in pts], fill=(0, 0, 0, 90))
shadow = shadow.filter(ImageFilter.GaussianBlur(30))
img.alpha_composite(shadow)
img.paste(grad, (0, 0), mask)

d = ImageDraw.Draw(img)
white = (255, 255, 255, 255)
dark = (31, 34, 41, 255)
hx, hy, hr = S / 2, S * 0.58, S * 0.25

def bez(p0, p1, p2, steps=40):
    return [((1-t)**2*p0[0] + 2*(1-t)*t*p1[0] + t*t*p2[0], (1-t)**2*p0[1] + 2*(1-t)*t*p1[1] + t*t*p2[1]) for t in [i/steps for i in range(steps+1)]]

# Horns: curved, from the top of the head out and up
for side in (-1, 1):
    base_in = (hx + side * hr * 0.30, hy - hr * 0.90)
    base_out = (hx + side * hr * 0.70, hy - hr * 0.66)
    tip = (hx + side * hr * 0.55, hy - hr * 1.62)
    outer = bez(base_out, (hx + side * hr * 1.12, hy - hr * 1.05), tip)
    inner = bez(tip, (hx + side * hr * 0.60, hy - hr * 1.10), base_in)
    d.polygon(outer + inner, fill=white)

d.ellipse([hx - hr, hy - hr, hx + hr, hy + hr], fill=white)

# Face: a waveform of five rounded bars
heights = [0.32, 0.62, 0.95, 0.62, 0.32]
bw = hr * 0.17
gap = hr * 0.11
total = len(heights) * bw + (len(heights) - 1) * gap
x0 = hx - total / 2
for i, h in enumerate(heights):
    x = x0 + i * (bw + gap)
    hh = hr * 0.95 * h
    d.rounded_rectangle([x, hy + hr*0.05 - hh/2, x + bw, hy + hr*0.05 + hh/2], radius=bw/2, fill=dark)

out = img.resize((1024, 1024), Image.LANCZOS)
out.save(sys.argv[1])
out.resize((256, 256), Image.LANCZOS).save(sys.argv[2])
