# SPDX-License-Identifier: MIT
# The app icon in layers, for Liquid Glass: draws mac/App/ETAPlayer.icon (open it in Icon Composer to see it).
# Then, with Xcode 26 or newer, compile it in mac/App; ETAPlayer.icns is the one for older Macs:
#   xcrun actool ETAPlayer.icon --compile . --app-icon ETAPlayer --platform macosx --minimum-deployment-target 14.0 --output-partial-info-plist /dev/null
# Needs Pillow and rsvg-convert.
import io,json,math,os,subprocess
from PIL import Image,ImageChops,ImageFilter
def make(d,outer,inner,wave,bg,w=62):
    os.makedirs(d+'/Assets',exist_ok=True)
    O="0,-70 66.6,-21.6 41.1,56.6 -41.1,56.6 -66.6,-21.6"; I="0,-35 33.3,-10.8 20.6,28.3 -20.6,28.3 -33.3,-10.8"
    def svg(n,body): open(f'{d}/Assets/{n}.svg','w').write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="1024" height="1024">{body}</svg>\n')
    def pent(pts,k,r): return f'<g transform="translate(512,540) scale({k})"><polygon points="{pts}" fill="#fff" stroke="#fff" stroke-width="{r}" stroke-linejoin="round"/></g>'
    svg('1-pentagon',pent(O,4.7,16)); svg('2-core',pent(I,4.9,14))
    # the wave as an outline: Apple's compiler closes and fills an open line
    seg=[((-90,0),(-70,-22),(-48,-22),(-28,0)),((-28,0),(-8,22),(12,22),(30,0)),((30,0),(48,-22),(70,-22),(90,0))]
    pts=[]
    for a,b,c_,e in seg:
        for n in range(0 if not pts else 1,25):
            t=n/24; u=1-t; f=lambda k:u**3*a[k]+3*u*u*t*b[k]+3*u*t*t*c_[k]+t**3*e[k]; g_=lambda k:3*u*u*(b[k]-a[k])+6*u*t*(c_[k]-b[k])+3*t*t*(e[k]-c_[k])
            l=math.hypot(g_(0),g_(1)); pts.append((512+4.5*f(0),528+4.5*f(1),g_(0)/l,g_(1)/l))
    h=w/2; up=[(x+h*dy,y-h*dx) for x,y,dx,dy in pts]; dn=[(x-h*dy,y+h*dx) for x,y,dx,dy in pts][::-1]
    p=lambda q:' '.join(f'{x:.1f} {y:.1f}' for x,y in q)
    svg('3-wave',f'<path fill="#fff" d="M{p(up[:1])} L{p(up[1:])} A{h} {h} 0 0 1 {p(dn[:1])} L{p(dn[1:])} A{h} {h} 0 0 1 {p(up[:1])} Z"/>')
    # Each layer casts its own shadow on the one below, further down and softer the higher it floats; Icon Composer's
    # own shadow is too faint to part them. Cut out under the layer itself, or it would show through the glass as grey.
    def shadow(n,down,blur,op):
        a=Image.open(io.BytesIO(subprocess.run(['rsvg-convert',f'{d}/Assets/{n}.svg'],stdout=subprocess.PIPE,check=True).stdout)).convert('RGBA').getchannel('A')
        s=Image.new('L',a.size); s.paste(a,(0,down)); s=s.filter(ImageFilter.GaussianBlur(blur)).point(lambda v:int(v*op))
        im=Image.new('RGBA',a.size,(8,4,40,0)); im.putalpha(ImageChops.multiply(s,ImageChops.invert(a))); im.save(f'{d}/Assets/{n}-shadow.png')
    shadow('3-wave',56,18,.7); shadow('2-core',52,24,.8); shadow('1-pentagon',60,34,.95)
    c=lambda h,a=1:'extended-srgb:'+','.join(f'{int(h[i:i+2],16)/255:.5f}' for i in(1,3,5))+f',{a:.5f}'
    def g(n,col,op,tr): return {"layers":[{"image-name":n+".svg","name":n,"fill":{"solid":c(col)},"glass":True,"opacity":op},{"image-name":n+"-shadow.png","name":n+"-shadow","glass":False}],"shadow":{"kind":"neutral","opacity":0.6},"specular":True,"translucency":{"enabled":tr>0,"value":tr}}
    json.dump({"fill":{"linear-gradient":[c(bg[0]),c(bg[1])]},"groups":[g('3-wave',wave,1,0.2),g('2-core',inner,.95,.5),g('1-pentagon',outer,.7,.5)],"supported-platforms":{"squares":"shared"}},open(d+'/icon.json','w'),indent=2)
os.chdir(os.path.dirname(os.path.abspath(__file__))+'/../mac/App')
make('ETAPlayer.icon','#a99cf5','#d6cfff','#f2c65a',('#6650e6','#2a2468'))
