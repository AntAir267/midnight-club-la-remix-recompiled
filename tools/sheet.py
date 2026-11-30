#!/usr/bin/env python3
# A contact sheet of watcher PNGs, for looking: sheet.py out.png [--crop x0,y0,x1,y1 in fractions] [--w 320] [--cols 6] files...
import sys
from PIL import Image
a = sys.argv[1:]; out = a.pop(0); crop = None; w = 320; cols = 6
while a and a[0].startswith('--'):
    k = a.pop(0); v = a.pop(0)
    if k == '--crop': crop = [float(x) for x in v.split(',')]
    elif k == '--w': w = int(v)
    elif k == '--cols': cols = int(v)
ims = []
for f in a:
    im = Image.open(f).convert('RGB')
    if crop: im = im.crop((int(crop[0]*im.width), int(crop[1]*im.height), int(crop[2]*im.width), int(crop[3]*im.height)))
    ims.append(im.resize((w, im.height * w // im.width)))
if not ims: sys.exit('no files')
h = ims[0].height; rows = (len(ims) + cols - 1) // cols
s = Image.new('RGB', (cols * w, rows * h))
for i, im in enumerate(ims): s.paste(im, (i % cols * w, i // cols * h))
s.save(out)
