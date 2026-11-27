# icona.py - Dibuixa la icona de l'app (resources/icona.png, 1024 x 1024): un quadrat arrodonit fosc (com la WING), la
# franja taronja de dalt, quatre faders a alçades diferents (el del mig, amb el capçal taronja) i els mesuradors.
# Es dibuixa a 4x i es redueix (vores suaus). python3 resources/icona.py
from PIL import Image, ImageDraw
import os
S = 4                                    # sobremostreig
W = 1024 * S
img = Image.new("RGBA", (W, W), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
def px(v): return int(round(v * S))
# el quadrat (graella de macOS: 824 x 824 a 100 px, radi ~185)
x0, y0, x1, y1, rad = 100, 100, 924, 924, 185
grad = Image.new("RGBA", (W, W), (0, 0, 0, 0))
gd = ImageDraw.Draw(grad)
for y in range(px(y0), px(y1)):
    t = (y - px(y0)) / (px(y1) - px(y0))
    c = tuple(int(a + (b - a) * t) for a, b in zip((58, 62, 70), (22, 24, 28)))
    gd.line([(px(x0), y), (px(x1), y)], fill=c + (255,))
mask = Image.new("L", (W, W), 0)
ImageDraw.Draw(mask).rounded_rectangle([px(x0), px(y0), px(x1), px(y1)], radius=px(rad), fill=255)
img.paste(grad, (0, 0), mask)
d = ImageDraw.Draw(img)
d.rounded_rectangle([px(x0), px(y0), px(x1), px(y1)], radius=px(rad), outline=(90, 95, 104, 255), width=px(6))
# la franja taronja (el color de la WING)
orange = (224, 86, 43, 255)
d.rounded_rectangle([px(230), px(190), px(794), px(222)], radius=px(16), fill=orange)
# quatre canals: la guia, el capçal i el mesurador
xs = [262, 412, 562, 712]
caps = [0.62, 0.40, 0.18, 0.50]          # alçada del capçal (0 = a dalt)
meters = [0.55, 0.78, 0.92, 0.66]        # nivell del mesurador (0..1)
top, bot = 290, 830
for i, x in enumerate(xs):
    # guia
    d.rounded_rectangle([px(x - 9), px(top), px(x + 9), px(bot)], radius=px(9), fill=(10, 11, 13, 255))
    # mesurador al costat (verd, i groc a dalt)
    mx = x + 54
    d.rounded_rectangle([px(mx - 10), px(top), px(mx + 10), px(bot)], radius=px(6), fill=(14, 16, 19, 255))
    h = (bot - top) * meters[i]
    ytop = bot - h
    yel = top + (bot - top) * 0.25
    d.rounded_rectangle([px(mx - 7), px(max(ytop, yel)), px(mx + 7), px(bot - 4)], radius=px(4), fill=(63, 191, 106, 255))
    if ytop < yel: d.rounded_rectangle([px(mx - 7), px(ytop), px(mx + 7), px(yel - 4)], radius=px(4), fill=(232, 197, 71, 255))
    # capçal del fader
    cy = top + 40 + (bot - top - 80) * caps[i]
    col = orange if i == 1 else (205, 208, 214, 255)
    d.rounded_rectangle([px(x - 46), px(cy - 30), px(x + 46), px(cy + 30)], radius=px(10), fill=col)
    d.rectangle([px(x - 38), px(cy - 3), px(x + 38), px(cy + 3)], fill=(30, 32, 36, 255) if i != 1 else (255, 230, 220, 255))
out = img.resize((1024, 1024), Image.LANCZOS)
here = os.path.dirname(os.path.abspath(__file__))
out.save(os.path.join(here, "icona.png"))
print("fet:", os.path.join(here, "icona.png"))
