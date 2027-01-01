# A big made-up library to look at: many_albums.py <new folder> [albums, 1000]. Three silent songs each, with covers and tags.
# Needs Pillow, ffmpeg and metaflac. SPDX-License-Identifier: MIT
import colorsys,os,random,shutil,subprocess,sys
from concurrent.futures import ProcessPoolExecutor
from PIL import Image,ImageDraw,ImageFont
A="Velvet Paper Northern Silver Hollow Golden Quiet Electric Distant Broken Amber Midnight Coastal Neon Wild Slow Glass Iron Lunar Crimson".split()
N="Harbor Signal Garden Machines Letters Rivers Avenue Horses Theory Gravity Season Mirrors Orchard Satellites Parade Weather Engine Lanterns Static Bloom".split()
G={"Ambient":(60,90),"Hip-Hop":(80,105),"Jazz":(85,170),"Soul":(75,115),"Pop":(95,130),"House":(118,130),"Techno":(126,142),"Rock":(100,165),"Drum & Bass":(168,178),"Classical":(60,140)}
def rgb(h,s,v): return tuple(int(255*c) for c in colorsys.hsv_to_rgb(h%1,s,v))
def cover(r,title,artist,path):
    n=500; h=r.random(); s=0 if r.random()<.12 else r.uniform(.5,.95); bg=rgb(h,s,r.choice([.25,.5,.85,.95])); hi=rgb(h+r.choice([0,.04,.5,.33]),s*.9,r.uniform(.6,1))
    im=Image.new("RGB",(n,n),bg); d=ImageDraw.Draw(im); k=r.randrange(6)
    if k==0:
        for i in range(8): q=n*(8-i)/16; d.ellipse([n/2-q,n/2-q,n/2+q,n/2+q],fill=hi if i%2 else bg)
    elif k==1:
        w=r.choice([20,40,70])
        for x in range(-n,n,w*2): d.polygon([(x,0),(x+w,0),(x+w+n,n),(x+n,n)],fill=hi)
    elif k==2:
        for y in range(n): d.line([(0,y),(n,y)],fill=tuple(int(a+(b-a)*y/n) for a,b in zip(bg,hi)))
        d.ellipse([310,70,430,190],fill=(245,240,225))
    elif k==3:
        for _ in range(26): x,y,q=r.randrange(n),r.randrange(n),r.randrange(15,90); d.ellipse([x-q,y-q,x+q,y+q],fill=rgb(h+r.uniform(-.06,.06),s,r.uniform(.3,1)))
    elif k==4: d.rectangle([60,60,440,330],fill=hi); d.polygon([(60,330),(200,150),(300,260),(360,200),(440,330)],fill=bg)
    else:
        for x in range(0,n,50):
            for y in range(0,n,50): d.rectangle([x,y,x+50,y+50],fill=rgb(h+r.uniform(-.03,.03),s,r.uniform(.25,.95)))
    f=lambda z:ImageFont.truetype("/System/Library/Fonts/Helvetica.ttc",z)
    d.rectangle([0,410,n,n],fill=bg); ink=(255,255,255) if sum(bg)<420 else (20,20,20)
    d.text((24,418),title,font=f(36),fill=ink); d.text((24,462),artist,font=f(22),fill=ink); im.save(path,quality=82)
def one(i):
    r=random.Random(i); a=f"The {A[i%20]} {N[(i//20+i)%20]}" if i%3 else f"{A[(i*7)%20]} {N[(i*3)%20]}"; t=f"{A[(i*11+i//20)%20]} {N[(i*13+i//50)%20]}"; g=r.choice(list(G)); y=r.randint(1959,2026); lo,hi=G[g]; b=r.randint(lo,hi)
    p=f"{a}/{y} - {t} {i}"; os.makedirs(p,exist_ok=True); cover(r,t,a,p+"/cover.jpg")
    for k in range(1,4):
        f=f"{p}/{k:02d}.flac"; shutil.copyfile("base.flac",f)
        tags=[f"TITLE={r.choice(A)} {r.choice(N)}",f"ARTIST={a}",f"ALBUM={t}",f"DATE={y}",f"GENRE={g}",f"TRACKNUMBER={k}"]+([f"BPM={max(40,b+r.randint(-3,3))}"] if i%12 else [])
        subprocess.run(["metaflac","--remove-all-tags"]+["--set-tag="+x for x in tags]+[f],check=True)
if __name__=="__main__":
    os.makedirs(sys.argv[1]); os.chdir(sys.argv[1])   # a new folder: nothing there is overwritten
    subprocess.run("ffmpeg -v error -f lavfi -i anullsrc=r=44100:cl=stereo:d=2 base.flac",shell=True,check=True)
    with ProcessPoolExecutor(5) as p: list(p.map(one,range(int((sys.argv+[1000])[2])),chunksize=20))
    os.remove("base.flac")
