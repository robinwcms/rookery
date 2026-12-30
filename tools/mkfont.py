"""Rasterise fonts and the bird sprites to 8-bit alpha for the kernel."""
import io, struct, math
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont
A="assets/atkinson-hyperlegible-"
FONTS=[("next-latin-400",16),("next-latin-700",16),("next-latin-800",24),("mono-latin-400",14),("next-latin-400",13)]
out=bytearray(b"RKFT"+struct.pack("<I",len(FONTS)))
def ttf(n,sz):
    f=TTFont(A+n+"-normal.woff2"); f.flavor=None; b=io.BytesIO(); f.save(b); b.seek(0); return ImageFont.truetype(b,sz)
body=bytearray(); heads=bytearray()
for n,sz in FONTS:
    f=ttf(n,sz); asc,desc=f.getmetrics(); heads+=struct.pack("<ii",asc,round((asc+desc)*1.06))
    for c in list(range(32,127))+list(range(160,256)):
        ch=chr(c); x0,y0,x1,y1=f.getbbox(ch); w,h=max(0,x1-x0),max(0,y1-y0); im=Image.new("L",(max(w,1),max(h,1)))
        ImageDraw.Draw(im).text((-x0,-y0),ch,255,font=f)
        d=im.tobytes() if c not in(32,160) else b""
        if c in(32,160): w=h=0
        heads+=struct.pack("<IbbBBHH",len(body),x0,y0,w,h,round(f.getlength(ch)),0); body+=d
out+=heads
# sprites: supersampled polygons
S=8
def poly(w,h,shapes):
    im=Image.new("L",(w*S,h*S)); d=ImageDraw.Draw(im)
    for k,v,p in shapes:
        q=[(x*S,y*S) for x,y in p]
        if k=="p": d.polygon(q,fill=v)
        elif k=="e": d.ellipse([q[0],q[1]],fill=v)
        else: d.line(q,fill=v,width=int(1.6*S))
    return im.resize((w,h),Image.LANCZOS)
def curve(pts,n=10):
    o=[]; P=[pts[-1]]+pts+[pts[0],pts[1]]
    for i in range(1,len(pts)+1):
        a,b,c,d=P[i-1],P[i],P[i+1],P[i+2]
        for k in range(n):
            t=k/n; o.append(tuple(.5*((2*b[j])+(-a[j]+c[j])*t+(2*a[j]-5*b[j]+4*c[j]-d[j])*t*t+(-a[j]+3*b[j]-3*c[j]+d[j])*t**3) for j in(0,1)))
    return o
perch=[("p",255,curve([(12,9),(16,5),(22,5),(26,9),(27,15),(31,22),(33,31),(30,39),(24,43),(17,40),(12,32),(10,22),(10,14)])),("p",255,[(25,7),(37,12.5),(26,14)]),("p",255,[(12,30),(24,41),(13,56),(8,55)]),("e",0,[(20.2,8),(23.2,11)]),("l",255,[(21,41),(21,48)]),("l",255,[(26,41),(26,48)])]
look=[("p",255,curve([(12,10),(16,5),(22,5),(26,8),(27,15),(31,22),(33,31),(30,39),(24,43),(17,40),(12,32),(10,22),(10,14)])),("p",255,[(24,5),(35,1.5),(27,11.5)]),("p",255,[(12,30),(24,41),(13,56),(8,55)]),("e",0,[(20.2,7),(23.2,10)]),("l",255,[(21,41),(21,48)]),("l",255,[(26,41),(26,48)])]
bodyf=[("p",255,curve([(14,30),(24,25),(38,24),(47,26),(50,30),(45,35),(34,37),(22,35)])),("p",255,[(48,27),(60,31),(48,33)]),("p",255,[(18,30),(2,27),(4,36),(18,35)]),("e",0,[(45,27.3),(47.6,29.9)])]
up=bodyf+[("p",255,[(22,29),(12,2),(21,6),(26,3),(30,10),(35,9),(40,28)])]
down=bodyf+[("p",255,[(22,31),(14,56),(22,52),(27,57),(31,50),(36,51),(40,31)])]
SP=[(perch,42,58),(look,42,58),(up,62,58),(down,62,58)]
out+=struct.pack("<I",len(SP)); off=len(body)
for sh,w,h in SP: out+=struct.pack("<III",w,h,len(body)); body+=poly(w,h,sh).tobytes()
out+=body; open("data/font.bin","wb").write(out); print("font.bin",len(out))
im=Image.new("L",(260,70),0); x=4
for sh,w,h in SP: im.paste(poly(w,h,sh),(x,6)); x+=w+8
im.resize((1040,280)).save("build/sprites.png")
