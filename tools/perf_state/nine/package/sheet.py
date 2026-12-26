"""contact sheet: sheet.py OUT.png DIR [DIR2]   (DIR2: rows of DIR | DIR2 | difference)"""
import sys
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw
out,*dirs=sys.argv[1:]; dirs=[Path(d) for d in dirs]
names=[p.stem for p in sorted(dirs[0].glob('*.raw'))]
def load(d,n):
    p=d/(n+'.raw')
    return Image.frombytes('RGB',(256,256),p.read_bytes(),'raw','BGRX') if p.exists() else Image.new('RGB',(256,256),(90,0,0))
k=len(dirs)+(len(dirs)==2); cols=8 if k==1 else 3; S=150
rows=(len(names)+cols-1)//cols; im=Image.new('RGB',(cols*(k*S+6),rows*(S+14)),(20,20,20)); dr=ImageDraw.Draw(im)
for i,n in enumerate(names):
    x,y=(i%cols)*(k*S+6),(i//cols)*(S+14); a=[load(d,n) for d in dirs]
    if len(a)==2: a.append(ImageChops.difference(*a).point(lambda v:min(255,v*4)))
    for j,b in enumerate(a): im.paste(b.resize((S,S)),(x+j*S,y+12))
    dr.text((x+2,y),n,fill=(255,255,255))
im.save(out)
