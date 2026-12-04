# Regenerates the 5x4 action bar icon atlas. Run from the repository root: python3 tools/android/make_action_bar_icons.py
import math
from PIL import Image, ImageDraw
S=4; C=64*S; COLS=5; ROWS=4
W=(255,255,255,255); T=(0,0,0,0)
def cell(fn):
    im=Image.new("RGBA",(C,C),T); d=ImageDraw.Draw(im); fn(d); return im.resize((64,64),Image.LANCZOS)
def p(*pts): return [(x*S,y*S) for x,y in pts]
def rot(pts,ang,cx=32,cy=32):
    a=math.radians(ang); out=[]
    for x,y in pts:
        dx,dy=x-cx,y-cy
        out.append((cx+dx*math.cos(a)-dy*math.sin(a), cy+dx*math.sin(a)+dy*math.cos(a)))
    return out
def rr(d,box,r,**k): d.rounded_rectangle([v*S for v in box],radius=r*S,**k)
def el(d,box,**k): d.ellipse([v*S for v in box],**k)
def ln(d,pts,w): d.line(p(*pts),fill=W,width=int(w*S),joint="curve")
def inv(d):
    rr(d,(14,20,50,56),8,fill=W); d.arc([v*S for v in (22,6,42,34)],180,360,fill=W,width=4*S)
    rr(d,(20,38,44,52),3,fill=T)
    rr(d,(24,30,40,34),2,fill=T)
def examine(d):
    el(d,(10,8,42,40),outline=W,width=5*S); ln(d,[(38,36),(54,54)],7)
def craft(d):
    d.polygon(p(*rot([(14,12),(50,12),(50,26),(14,26)],-35)),fill=W)
    d.polygon(p(*rot([(28,26),(36,26),(36,58),(28,58)],-35)),fill=W)
def mapi(d):
    d.polygon(p((6,14),(22,8),(22,50),(6,56)),fill=W); d.polygon(p((26,8),(38,14),(38,56),(26,50)),fill=W)
    d.polygon(p((42,14),(58,8),(58,50),(42,56)),fill=W)
def attack(d):
    d.polygon(p(*rot([(29,4),(35,4),(35,40),(29,40)],45)),fill=W)
    d.polygon(p(*rot([(29,2),(32,-4),(35,2)],45)),fill=W)
    d.polygon(p(*rot([(18,40),(46,40),(46,45),(18,45)],45)),fill=W)
    d.polygon(p(*rot([(29,45),(35,45),(35,58),(29,58)],45)),fill=W)
def wield(d):
    d.polygon(p((10,8),(32,4),(54,8),(54,30),(32,60),(10,30)),fill=W)
    d.polygon(p((17,14),(32,11),(47,14),(47,28),(32,50),(17,28)),fill=T)
    d.polygon(p((32,11),(47,14),(47,28),(32,50)),fill=W)
def pickup(d):
    ln(d,[(32,40),(32,10)],6); d.polygon(p((18,22),(32,6),(46,22)),fill=W)
    ln(d,[(10,40),(10,56),(54,56),(54,40)],6)
def wait(d):
    d.polygon(p((14,6),(50,6),(32,30)),fill=W); d.polygon(p((14,58),(50,58),(32,34)),fill=W)
    rr(d,(10,2,54,8),2,fill=W); rr(d,(10,56,54,62),2,fill=W)
def vehicle(d):
    el(d,(6,6,58,58),outline=W,width=6*S); el(d,(25,25,39,39),fill=W)
    ln(d,[(32,32),(32,56)],6); ln(d,[(32,32),(10,24)],6); ln(d,[(32,32),(54,24)],6)
def char(d):
    el(d,(20,6,44,30),fill=W); d.pieslice([v*S for v in (8,34,56,82)],180,360,fill=W)
def look(d):
    pts=[(4+56*t/40, 32-20*math.sin(math.pi*t/40)) for t in range(41)]
    pts+=[(4+56*t/40, 32+20*math.sin(math.pi*t/40)) for t in range(40,-1,-1)]
    d.line(p(*pts,pts[0]),fill=W,width=5*S,joint="curve")
    el(d,(22,22,42,42),fill=W)
def fire(d):
    el(d,(10,10,54,54),outline=W,width=5*S); ln(d,[(32,2),(32,22)],5); ln(d,[(32,42),(32,62)],5)
    ln(d,[(2,32),(22,32)],5); ln(d,[(42,32),(62,32)],5); el(d,(28,28,36,36),fill=W)
def drop(d):
    ln(d,[(32,6),(32,36)],6); d.polygon(p((18,28),(32,44),(46,28)),fill=W)
    ln(d,[(10,40),(10,56),(54,56),(54,40)],6)
def sleep(d):
    el(d,(8,8,52,52),fill=W); el(d,(22,2,66,46),fill=T)
    ln(d,[(40,36),(52,36),(40,48),(52,48)],4)
def save(d):
    ln(d,[(30,8),(10,8),(10,56),(30,56)],6); ln(d,[(24,32),(54,32)],6); d.polygon(p((42,18),(58,32),(42,46)),fill=W)
def more(d):
    for x in (14,32,50): el(d,(x-6,26,x+6,38),fill=W)
def gear(d):
    el(d,(14,14,50,50),fill=W)
    for i in range(8):
        a=i*45; d.polygon(p(*rot([(27,4),(37,4),(37,18),(27,18)],a)),fill=W)
    el(d,(24,24,40,40),fill=T)
def close(d):
    ln(d,[(12,12),(52,52)],8); ln(d,[(52,12),(12,52)],8)
def left(d): d.polygon(p((46,8),(46,56),(14,32)),fill=W)
def right(d): d.polygon(p((18,8),(18,56),(50,32)),fill=W)
fns=[inv,examine,craft,mapi,attack,wield,pickup,wait,vehicle,char,look,fire,drop,sleep,save,more,gear,close,left,right]
atlas=Image.new("RGBA",(64*COLS,64*ROWS),T)
for i,f in enumerate(fns): atlas.paste(cell(f),((i%COLS)*64,(i//COLS)*64))
atlas.save("android/app/src/main/assets/android/actionbar_icons.png",optimize=True)
