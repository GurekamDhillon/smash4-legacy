# Smash 4 Legacy menu mockups, v9. Draws everything as SVG and renders it with Chrome (playwright).
# NOT runnable as shipped: it reads character cut-outs (h*.png, fal3.png) and screenshots (o1.jpg, o2.png, o3.jpg, g*.jpg, l*.jpg) that are left out on purpose.
import cv2,numpy as np,re
import base64, cv2, numpy as np, os
from playwright.sync_api import sync_playwright
W,H=1456,819
def uri(img,ext='.png'):
    return 'data:image/%s;base64,'%('png' if ext=='.png' else 'jpeg')+base64.b64encode(cv2.imencode(ext,img,[1,95] if ext=='.jpg' else [])[1]).decode()
def font(n,f,w,s):
    p=f'node_modules/@fontsource/{f}/files/{f}-latin-{w}-{s}.woff2'
    return "@font-face{font-family:%s;src:url(data:font/woff2;base64,%s)}"%(n,base64.b64encode(open(p,'rb').read()).decode())
CSS=font('T','barlow-condensed',800,'italic')+font('L','barlow-condensed',700,'normal')+'''
*{margin:0}body{width:1456px;height:819px;overflow:hidden;background:#071a33}svg{display:block}text{font-family:T}.l{font-family:L}'''
o1=cv2.imread('o1.jpg');o2=cv2.imread('o2.png');o3=cv2.imread('o3.jpg')
DEF='''<defs>
<linearGradient id="bg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#0a2a52"/><stop offset=".5" stop-color="#0b3f6b"/><stop offset="1" stop-color="#06172f"/></linearGradient>
<radialGradient id="gl"><stop offset="0" stop-color="#2fd0d8" stop-opacity=".42"/><stop offset="1" stop-color="#2fd0d8" stop-opacity="0"/></radialGradient>
<linearGradient id="b1" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1f86e0"/><stop offset="1" stop-color="#0f57ad"/></linearGradient>
<linearGradient id="t1" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2cc9cf"/><stop offset="1" stop-color="#12929f"/></linearGradient>
<linearGradient id="pl" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#eaf8fc"/><stop offset="1" stop-color="#bfe3ee"/></linearGradient>
<linearGradient id="br" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#103d6b"/><stop offset="1" stop-color="#1b7f97"/></linearGradient>
<linearGradient id="dk" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0d2f57"/><stop offset="1" stop-color="#061730"/></linearGradient>
<pattern id="g" width="64" height="64" patternUnits="userSpaceOnUse" patternTransform="skewX(-20)"><path d="M0 0H64M0 0V64" stroke="#7fe6ee" stroke-opacity=".10" stroke-width="1.5"/></pattern></defs>'''
N='#041022'
def bg():
    s=f'{DEF}<rect width="{W}" height="{H}" fill="url(#bg)"/><rect width="{W}" height="{H}" fill="url(#g)"/><ellipse cx="1050" cy="330" rx="760" ry="470" fill="url(#gl)"/><ellipse cx="150" cy="800" rx="560" ry="330" fill="url(#gl)"/>'
    for x,w,o in((250,90,.05),(420,24,.08),(980,150,.05),(1220,34,.09)): s+=f'<path d="M{x} 0h{w}L{x+w-300} {H}h{-w}z" fill="#bff6ff" opacity="{o}"/>'
    return s
def tx(x,y,t,size,fill='#fff',st=N,sw=None,a='start',cls='',ex=''):
    sw=size*.16 if sw is None else sw
    return f'<text class="{cls}" x="{x}" y="{y}" font-size="{size}" text-anchor="{a}" fill="{fill}" stroke="{st}" stroke-width="{sw}" stroke-linejoin="round" paint-order="stroke" {ex}>{t}</text>'
def icon(x0,y0,x1,y1,col,light=False,th=90):
    c=cv2.cvtColor(o1[y0:y1,x0:x1],cv2.COLOR_BGR2GRAY).astype(float); c=cv2.resize(c,None,fx=2,fy=2,interpolation=cv2.INTER_CUBIC)
    a=np.clip((c-th)/30+.5,0,1) if light else np.clip((th-c)/30+.5,0,1)
    im=np.zeros(c.shape+(4,),np.uint8); im[...,:3]=col[::-1]; im[...,3]=a*255
    return f'<image x="{x0}" y="{y0}" width="{x1-x0}" height="{y1-y0}" href="{uri(im)}"/>'
def crop(o,x,y,w,h,ex=''): return f'<image x="{x}" y="{y}" width="{w}" height="{h}" preserveAspectRatio="none" href="{uri(o[y:y+h,x:x+w],".jpg")}" {ex}/>'
navy=(4,16,34)
def back(x,y): return f'<g transform="translate({x} {y})" fill="none" stroke="#dff8fb" stroke-width="12"><path d="M22 14H54a17 17 0 0 1 0 36H4"/><path d="M28 0V28L0 14z" fill="#dff8fb" stroke="none"/></g>'
def logo(x,y,s): return f'<g transform="translate({x} {y}) scale({s})">'+tx(0,0,'SMASH 4',30,'#dff8fb')+tx(-6,38,'LEGACY',52,'#35d3da')+'</g>'


rng=np.random.default_rng(7)
CSS=CSS+''.join(["@font-face{font-family:A;src:url(data:font/woff2;base64,%s)}"%base64.b64encode(open('node_modules/@fontsource/anton/files/anton-latin-400-normal.woff2','rb').read()).decode(),
 "@font-face{font-family:R;src:url(data:font/woff2;base64,%s)}"%base64.b64encode(open('node_modules/@fontsource/russo-one/files/russo-one-latin-400-normal.woff2','rb').read()).decode()])+'.a{font-family:A}.r{font-family:R}.l{font-family:L}'
def noise(w,h,base,oct):
    o=np.zeros((h,w),np.float32);am=1;t=0
    for i in range(oct):
        n=rng.random((max(2,h*base*2**i//w+2),base*2**i+2)).astype(np.float32);o+=am*cv2.resize(n,(w,h),interpolation=cv2.INTER_CUBIC);t+=am;am*=.55
    return np.clip(o/t,0,1)
def space():
    w,h=2560,1440;n=noise(w,h,4,6);m=noise(w,h,3,5)
    yy=np.linspace(-1,1,h)[:,None];band=np.exp(-(yy*1.7)**2)
    v=np.clip((n-.32)*1.9,0,1)*(.3+.9*band)
    c0,c1,c2=np.array([38,24,10.]),np.array([135,88,30.]),np.array([185,170,55.])
    v=np.clip(v*1.6,0,1);im=c0+(c1-c0)*v[...,None];im+=(c2-c1)*(np.clip((m-.45)*2.4,0,1)*v)[...,None]
    s=np.zeros((h,w),np.float32)
    for r,k,q in((0,2600,150),(1,420,200),(2,60,255)):
        for x,y in zip(rng.integers(0,w,k),rng.integers(0,h,k)): cv2.circle(s,(int(x),int(y)),r,float(q*rng.uniform(.3,1)*(.35+.65*band[y,0])),-1,cv2.LINE_AA)
    im+=(s+cv2.GaussianBlur(s,(0,0),3)*1.2)[...,None]*np.array([1,.93,.8])
    ov=np.zeros((h,w),np.float32);a=88;H=int(a*.866)
    for j in range(-1,h//H+2):
        for i in range(-2,w//a*2+4):
            x=i*a/2;up=(i+j)%2==0;y0=j*H
            p=np.array([[x,y0+H],[x+a,y0+H],[x+a/2,y0]] if up else [[x,y0],[x+a,y0],[x+a/2,y0+H]],np.int32)
            if rng.random()<.42: cv2.fillPoly(ov,[p],float(rng.uniform(4,26)),cv2.LINE_AA)
            cv2.polylines(ov,[p],True,-16.,1,cv2.LINE_AA)
    return np.clip(im+ov[...,None]*np.array([1,.95,.75]),0,255).astype(np.uint8)
SP=uri(space(),'.jpg')
def emb(x,y,r,c,o=1): return ring(x,y,r,c,o)
LD='<pattern id="tri" width="52" height="90" patternUnits="userSpaceOnUse"><path d="M0 0H52L26 45zM0 90H52L26 45z" fill="#fff" fill-opacity=".055"/><path d="M0 0L26 45L0 90M52 0L26 45L52 90M0 0H52M0 45H52" stroke="#000" stroke-opacity=".16" fill="none"/></pattern><radialGradient id="vg" cx=".5" cy=".48" r=".75"><stop offset=".55" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".55"/></radialGradient><linearGradient id="lm" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff"/><stop offset=".46" stop-color="#d9f6fb"/><stop offset=".50" stop-color="#35b6c9"/><stop offset=".78" stop-color="#9fe9f1"/><stop offset="1" stop-color="#fff"/></linearGradient><linearGradient id="lt" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#fff" stop-opacity="0"/><stop offset=".2" stop-color="#fff"/><stop offset="1" stop-color="#3fd6e2"/></linearGradient><filter id="gw" x="-40%" y="-40%" width="180%" height="180%"><feGaussianBlur stdDeviation="7"/></filter><filter id="gs" x="-40%" y="-40%" width="180%" height="180%"><feGaussianBlur stdDeviation="16"/></filter>'
D=DEF.replace('</defs>','''<linearGradient id="wh" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffffff"/><stop offset="1" stop-color="#cfd3d8"/></linearGradient>
<linearGradient id="gy" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#5f6b73"/><stop offset="1" stop-color="#3f4a52"/></linearGradient>
<linearGradient id="gol" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fffbd2"/><stop offset="1" stop-color="#efd873"/></linearGradient>
<linearGradient id="cel" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#123f4c"/><stop offset="1" stop-color="#04161f"/></linearGradient>'''+LD+'</defs>')
def T(x,y,t,s,f='#fff',st='#000',sw=None,a='start',c='a',ex='',sx=1.12,sk=0):
    sw=s*.13 if sw is None else sw;e=s*.028 if c=='a' else 0;m=1.07 if c=='a' else 1
    g=f'<g transform="translate({x} {y}) skewX({-sk}) scale({sx*m} 1)" stroke-linejoin="round" font-size="{s}" text-anchor="{a}">'
    if sw: g+=f'<text class="{c}" fill="{st}" stroke="{st}" stroke-width="{sw+e}" {ex}>{t}</text>'
    return g+f'<text class="{c}" fill="{f}" stroke="{f}" stroke-width="{e}" {ex}>{t}</text></g>'
def CT(cx,cy,g,mw=0): return f'<g class="ct" data-x="{cx}" data-y="{cy}" data-w="{mw}">{g}</g>'
JS='''()=>{for(const g of document.querySelectorAll('.ct')){const cx=+g.dataset.x,mw=+g.dataset.w,f=[...g.querySelectorAll('text')].pop(),b=f.getBBox(),m=g.parentNode.getCTM().inverse().multiply(f.getCTM());
 const X=[[b.x,b.y],[b.x+b.width,b.y],[b.x,b.y+b.height],[b.x+b.width,b.y+b.height]].map(p=>m.a*p[0]+m.c*p[1]+m.e);const lo=Math.min(...X),hi=Math.max(...X),w=m.a*b.width,sc=mw&&w>mw?mw/w:1;
 g.setAttribute('transform',`translate(${cx-(lo+hi)/2*sc} 0) scale(${sc} 1)`)}}'''
def Q(cx,cy,h,f='#eef4f6',st='#10181d',sw=9):
    k=h/150;p='M-37 -30C-37 -86 37 -86 37 -34C37 -4 0 -6 0 27';d='M-15 45H15V75H-15z'
    return f'<g transform="translate({cx} {cy}) scale({k})"><g fill="none" stroke="{st}" stroke-width="{28+2*sw/k}" stroke-linejoin="round"><path d="{p}"/></g><path d="{d}" fill="{st}" stroke="{st}" stroke-width="{2*sw/k}" stroke-linejoin="round"/><path d="{p}" fill="none" stroke="{f}" stroke-width="28"/><path d="{d}" fill="{f}"/></g>'
def SC(x,y,t,s,f='#fff',st='#000',a='start',sk=14,sw=None,sx=1.05):   # versalitas inclinadas
    q=''.join(f'<tspan font-size="{s if ch.isupper() or not ch.isalpha() else s*.78}">{ch.upper() if ch!="&" else "&amp;"}</tspan>' for ch in t)
    return T(x,y,q,s,f,st,sw,a,'a','',sx,sk)
def aurora(paths,seed,amt=1.):
    w,h=1920,1080;R=np.random.default_rng(seed);im=np.zeros((h//2,w//2,3),np.float32);yy=np.arange(h//2)[:,None].astype(np.float32);xx=np.arange(w//2)[None].astype(np.float32)
    for (y0,sl,A,L,ph,wd,col,o) in paths:
        t=xx/(w/2);cy=(y0+sl*(t-.5)+A*np.sin(t*L+ph))*h/2;env=np.clip(np.sin(np.clip(t*1.08-.04,0,1)*3.1416),0,1)**.8
        d=yy-cy
        body=np.where(d<0,np.exp(-(d/(wd*3.2))**2),np.exp(-(d/(wd*.55))**2))*(.72+.28*np.sin(xx/7+3*np.sin(xx/31+ph)))
        core=np.exp(-(d/1.6)**2)*1.5+np.exp(-(d/6)**2)*.55
        im+=((body*.55+core)*env*o)[...,None]*np.array(col,np.float32)
    im=im+cv2.GaussianBlur(im,(0,0),14)*.7
    im=cv2.resize(im*amt,(w,h),interpolation=cv2.INTER_CUBIC)
    for _ in range(90):
        p=paths[R.integers(len(paths))];t=R.uniform(.08,.92);y=(p[0]+p[1]*(t-.5)+p[2]*np.sin(t*p[3]+p[4]))*h+R.normal(0,46);rr=R.uniform(.7,2.4)
        cv2.circle(im,(int(t*w),int(y)),int(round(rr)),[float(c)*R.uniform(.5,1.4)*amt for c in p[6]],-1,cv2.LINE_AA)
    return f'<image width="{W}" height="{H}" style="mix-blend-mode:screen" href="{uri(np.clip(im+cv2.GaussianBlur(im,(0,0),5)*.25,0,255).astype(np.uint8),".jpg")}"/>'
CY,VI,IC=(235,205,60),(235,90,130),(255,240,190)
def shards(pts,seed):
    R=np.random.default_rng(seed);s='<g>'
    for (x,y,sz,o) in pts:
        a=R.uniform(0,6.28);q=[(x+sz*np.cos(a+k*2.094+R.uniform(-.35,.35))*R.uniform(.7,1.25),y+sz*np.sin(a+k*2.094)*R.uniform(.7,1.2)) for k in range(3)]
        P=' '.join(f'{u:.1f},{v:.1f}' for u,v in q);c=((q[0][0]+q[1][0])/2,(q[0][1]+q[1][1])/2)
        s+=f'<g opacity="{o}"><polygon points="{P}" fill="#6fe9f2" fill-opacity=".20" stroke="#dffcff" stroke-width="1.6" stroke-opacity=".8"/><polygon points="{q[0][0]:.1f},{q[0][1]:.1f} {c[0]:.1f},{c[1]:.1f} {q[2][0]:.1f},{q[2][1]:.1f}" fill="#fff" fill-opacity=".26"/></g>'
    return s+'</g>'
def ring(x,y,r,c,o):    # emblema: anillo partido en 4 y un corte de luz
    import math
    s=f'<g transform="translate({x} {y})" opacity="{o}">'
    for k in range(4):
        a0,a1=math.radians(k*90+20),math.radians(k*90+84);R1,R2=r,r*.80
        s+=f'<path d="M{R1*math.cos(a0):.1f} {R1*math.sin(a0):.1f}A{R1} {R1} 0 0 1 {R1*math.cos(a1):.1f} {R1*math.sin(a1):.1f}L{R2*math.cos(a1-.12):.1f} {R2*math.sin(a1-.12):.1f}A{R2} {R2} 0 0 0 {R2*math.cos(a0+.12):.1f} {R2*math.sin(a0+.12):.1f}z" fill="{c}"/>'
    s+=f'<circle r="{r*1.10}" fill="none" stroke="{c}" stroke-width="{r*.022}" stroke-dasharray="{r*1.15} {r*.578}" transform="rotate(28)"/><circle r="{r*.68}" fill="none" stroke="{c}" stroke-width="{r*.03}"/>'
    return s+f'<path d="M{-r*1.35} {r*.62}L{r*1.35} {-r*.74}L{r*.2} {r*.02}z" fill="{c}"/></g>'
GL={'L':(84,'M0 0H37V73H86L74 100H0z'),
'E':(92,'M0 0H95L83 26H35V37H80L69 63H35V74H85L73 100H0z'),
'G':(98,'M102 0H46C15 0 0 20 0 52C0 83 16 100 46 100H92V45H57L47 65H60V75H51C39 75 34 66 34 52C34 36 41 26 54 26H90z'),
'A':(104,'M43 0H82L106 100H70L66 81H37L31 100H-6zM56 33L45 58H62z'),
'C':(94,'M99 0H46C15 0 0 20 0 52C0 83 16 100 46 100H82L94 74H52C40 74 34 66 34 51C34 36 41 26 54 26H87z'),
'Y':(108,'M-2 0H36L52 31L73 0H114L70 60V100H35V60z'),
'S':(92,'M97 0H32C10 0 0 11 0 31C0 53 12 63 32 63H54C61 63 61 74 54 74H4L-8 100H60C82 100 94 88 94 68C94 46 82 37 62 37H41C34 37 34 26 41 26H85z'),
'M':(118,'M0 0H41L59 45L78 0H119V100H85V50L69 88H49L34 50V100H0z'),
'H':(98,'M0 0H35V37H63V0H98V100H63V63H35V100H0z')}
def word(t,x,y,sc,gap=9):
    d='';X=x
    for ch in t:
        w,p=GL[ch];d+=f'<path transform="translate({X:.2f} {y}) scale({sc})" d="{p}"/>';X+=(w+gap)*sc
    return d,X-gap*sc
def SW(cx,cy,h,t='SMASH'):
    k=h/100;d,R=word(t,0,0,1,10)
    return f'<g transform="translate({cx} {cy}) scale({k}) skewX(-17) translate({-R/2} -50)"><linearGradient id="sw" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="100"><stop offset="0" stop-color="#fffbe6"/><stop offset=".49" stop-color="#ffdf7a"/><stop offset=".5" stop-color="#f0a92a"/><stop offset="1" stop-color="#ffe9a0"/></linearGradient><g fill="#000" fill-rule="evenodd" stroke="#000" stroke-width="22">{d}</g><g fill="url(#sw)" fill-rule="evenodd">{d}</g></g>'
def LG(x,y,k,plate=False):
    # todo se dibuja recto y se inclina una sola vez: los bordes izquierdo y derecho quedan parejos y el centro es exacto
    b=.70;b1,R=word('LEGACY',0,50,b,7);s1=.36;a1,X=word('SMASH',0,-4,s1,10);u=s1
    X+=27*u;f=f'M{X+58*u:.1f} 0H{X+94*u:.1f}V{50*u:.1f}H{R:.1f}L{R-7:.1f} {78*u:.1f}H{X+94*u:.1f}V{100*u:.1f}H{X+58*u:.1f}V{78*u:.1f}H{X-4*u:.1f}V{52*u:.1f}zM{X+58*u:.1f} {30*u:.1f}L{X+35*u:.1f} {52*u:.1f}H{X+58*u:.1f}z'
    four=f'<path fill-rule="evenodd" transform="translate(0 -4)" d="{f}"/>';top=a1+four;low=b1
    bar=f'<path d="M0 129H{R:.1f}V145H0z"/>';H0=145
    g=lambda body,fill,st='none',sw=0:f'<g fill="{fill}" fill-rule="evenodd" stroke="{st}" stroke-width="{sw}" stroke-linejoin="miter" stroke-miterlimit="3">{body}</g>'
    al=top+low+bar;u1=f'l{int(x)}{int(y)}'
    gs='<stop offset="0" stop-color="#fffbe6"/><stop offset=".49" stop-color="#ffdf7a"/><stop offset=".5" stop-color="#ee9f1f"/><stop offset="1" stop-color="#ffe9a0"/>'
    df=f'<linearGradient id="{u1}a" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="100"><stop offset="0" stop-color="#ffffff"/><stop offset=".49" stop-color="#c4f0f8"/><stop offset=".5" stop-color="#1497b0"/><stop offset=".74" stop-color="#4fcfe0"/><stop offset="1" stop-color="#eafdff"/></linearGradient><linearGradient id="{u1}b" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="100">{gs}</linearGradient><linearGradient id="{u1}d" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="{100*s1:.1f}">{gs}</linearGradient><linearGradient id="{u1}c" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="{R:.0f}" y2="0"><stop offset="0" stop-color="#0d6f8f"/><stop offset=".5" stop-color="#2fd3e4"/><stop offset="1" stop-color="#0d6f8f"/></linearGradient><clipPath id="{u1}k">{low}</clipPath>'
    s=f'<g transform="translate({x} {y}) scale({k*380/R*.95:.4f}) skewX(-19) translate({-R/2:.1f} {-H0/2})">{df}'
    s+=f'<g filter="url(#gs)" opacity=".75">{g(al,"#19c3dc","#19c3dc",10)}</g>'
    s+=f'<g transform="translate(-3 5)" opacity=".55">{g(al,"#000","#000",13)}</g>'
    s+=g(al,'#03141d','#03141d',14)+g(low+bar,'#eafcff','#eafcff',7.5)+g(low+bar,'#04202c','#04202c',4)+g(top,'#3a1d02','#3a1d02',4)
    s+=g(low,f'url(#{u1}a)')+g(a1,f'url(#{u1}b)')+g(four,f'url(#{u1}b2)'.replace('b2','d'))+g(bar,f'url(#{u1}c)')
    s+=f'<rect x="0" y="129" width="{R:.1f}" height="16" fill="url(#tri)"/><rect x="0" y="129" width="{R:.1f}" height="4" fill="#fff" opacity=".5"/>'
    s+=f'<g clip-path="url(#{u1}k)"><path d="M{R*.30:.0f} 40h26L{R*.30-10:.0f} 130h-26zM{R*.30+36:.0f} 40h9L{R*.30-1:.0f} 130h-9z" fill="#fff" opacity=".55"/><path d="M0 50H{R:.0f}" stroke="#fff" stroke-width="3" opacity=".9"/></g></g>'
    return s
def stagefx(cx,cy):
    import math
    s=f'<radialGradient id="sfx"><stop offset="0" stop-color="#7ff4ff" stop-opacity=".55"/><stop offset=".45" stop-color="#1fa9c8" stop-opacity=".28"/><stop offset="1" stop-color="#1fa9c8" stop-opacity="0"/></radialGradient><ellipse cx="{cx}" cy="{cy}" rx="330" ry="135" fill="url(#sfx)" style="mix-blend-mode:screen"/>'
    for i in range(22):
        a=i*math.tau/22+.07;r1,r2=122,150+58*((i*7)%5)/4;w=.012+.010*((i*3)%4)
        p=lambda r,t:f'{cx+r*1.55*math.cos(t):.1f} {cy+r*.72*math.sin(t):.1f}'
        s+=f'<path d="M{p(r1,a)}L{p(r2,a-w)}L{p(r2,a+w)}z" fill="#c9fbff" opacity="{.07+.03*(i%4)}"/>'
    s+=f'<g opacity=".95">{ring(cx,cy,88,"#25c4d8",.30)}</g>'
    s+=f'<g transform="translate({cx} {cy})" fill="none" stroke="#bff6fb"><circle r="100" stroke-width="6" stroke-dasharray="1.6 8.87" opacity=".5"/><circle r="78" stroke-width="1.4" opacity=".55"/></g>'
    # base donde apoya el logo
    return s+f'<path d="M{cx-250} {cy+76}H{cx+250}L{cx+222} {cy+84}H{cx-222}z" fill="#25c4d8" opacity=".35"/><path d="M{cx-170} {cy+80}H{cx+170}" stroke="#dffcff" stroke-width="2"/>'
def sil(b,col,s=1):  # silueta grande detras del icono
    return icon(*b,col)
BK='#000'
def big(b,x,y,w,h,col,clip,o=1):
    x0,y0,x1,y1=b;c=cv2.cvtColor(o1[y0:y1,x0:x1],cv2.COLOR_BGR2GRAY).astype(float);c=cv2.resize(c,None,fx=6,fy=6,interpolation=cv2.INTER_CUBIC)
    a=np.clip((90-cv2.GaussianBlur(c,(0,0),3))/20+.5,0,1);im=np.zeros(c.shape+(4,),np.uint8);im[...,:3]=col[::-1];im[...,3]=a*255
    return f'<image clip-path="url(#{clip})" x="{x}" y="{y}" width="{w}" height="{h}" opacity="{o}" href="{uri(im)}"/>'
def btn(x,y,ch,col,r=13): return f'<circle cx="{x}" cy="{y}" r="{r+2.5}" fill="#04090c"/><circle cx="{x}" cy="{y}" r="{r}" fill="{col}"/><path d="M{x-r*.8} {y-r*.25}A{r*.85} {r*.85} 0 0 1 {x+r*.8} {y-r*.25}Q{x} {y-r*.65} {x-r*.8} {y-r*.25}z" fill="#fff" opacity=".45"/>'+CT(x,0,T(x,y+r*.52,ch,r*1.25,'#fff',sw=0,a='middle',sx=1.05))
def hints(x,y,items):
    s=''
    for ch,col,t,w in items: s+=btn(x,y,ch,col,9.5)+T(x+18,y+7.5,t,19,'#dbe6ea','#04090c',3,sx=1.08);x+=w
    return s
def main():
    s=D+f'<image width="{W}" height="{H}" href="{SP}"/>'
    s+=aurora([(.60,-.30,.07,5.2,.3,46,CY,.62),(.66,-.36,.06,6.1,1.5,30,VI,.62),(.55,-.22,.08,4.2,2.6,18,IC,.34),(.86,-.12,.04,5.,2.,24,VI,.45)],3,.85)+ring(1010,430,470,'#7fe6f0',.10)+shards([(1392,300,34,.8),(1420,590,24,.7),(1270,350,15,.6),(70,470,30,.6),(60,640,46,.55),(985,130,20,.7),(760,665,0,.5),(1400,120,18,.7),(105,320,14,.6),(1010,330,14,.5)],5)+f'<rect width="{W}" height="{H}" fill="url(#vg)"/>'
    s+=f'<path d="M0 0H1456V42H890L858 104H92L30 0z" fill="#0a3140" opacity=".45"/><path d="M0 819V745H92L128 700H560" fill="none"/><path d="M0 819L44 760H270L300 730H1190L1222 690H1400L1456 780V819z" fill="#0a3140" opacity=".45"/>'
    s+=f'<path d="M26 -8L92 98H300" stroke="{BK}" stroke-width="12" fill="none"/><path d="M838 82L874 40H1396L1424 -8" stroke="{BK}" stroke-width="15" fill="none" stroke-linejoin="round"/><path d="M306 54H862L836 96Q830 104 818 104H306q-25 0-25-25t25-25z" fill="{BK}"/>'
    s+=f'<circle cx="306" cy="79" r="20" fill="#f0474b"/>'+ring(306,79,13,'#000',1)+CT(560,0,T(560,95,'SELECT MODE',36,'#c9cdd0',sw=0,a='middle',sx=1.2))
    s+='<path d="M792 64h20l-14 30h-20z" fill="#5a5d55"/><path d="M820 64h20l-14 30h-20z" fill="#f0474b"/>'
    # avisos
    s+=f'<path d="M0 118H226q16 0 14 16l-10 62q-3 16-18 16H0z" fill="{BK}"/><clipPath id="nc"><path d="M0 128H221q9 0 8 9l-6 34H0z"/></clipPath><rect width="240" height="180" fill="#8a5a08" clip-path="url(#nc)"/>'+big((150,114,192,157),0,96,110,112,(255,180,0),'nc')+'<g transform="translate(0 14)">'+icon(82,114,192,157,(0,0,0))+'</g>'+T(112,203,'NOTICES &amp; ESHOP',24,'#ffe3a0',sw=0,a='middle')
    out='M945 142H520C270 142 128 290 128 432C128 545 215 632 335 632H458z';inn='M868 166H524C300 166 158 300 158 430C158 525 235 604 335 604H440z'
    # base chica
    s+=f'<path d="M590 540H772L866 632H1104L1184 714H760L722 680H600q-16 0-22-18L520 640z" fill="{BK}"/>'
    s+=f'<path d="{out}" fill="none" stroke="#ff5a4a" stroke-width="70" stroke-linejoin="round" filter="url(#gs)" opacity=".75"/><linearGradient id="rr" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff4a4a"/><stop offset=".5" stop-color="#e01d25"/><stop offset="1" stop-color="#ff6a55"/></linearGradient><path d="{out}" fill="none" stroke="url(#wh)" stroke-width="54" stroke-linejoin="round"/><path d="{out}" fill="none" stroke="url(#rr)" stroke-width="34" stroke-linejoin="round"/><path d="{out}" fill="{BK}" stroke="{BK}" stroke-width="5" stroke-linejoin="round"/>'
    s+=f'<clipPath id="k"><path d="{inn}"/></clipPath><g clip-path="url(#k)"><rect x="150" y="160" width="740" height="450" fill="url(#wh)"/>'+ring(520,352,215,'#ffc3ba',1)+'<rect x="150" y="160" width="740" height="450" fill="url(#tri)" style="mix-blend-mode:multiply" opacity=".9"/><path d="M150 160H890V300Q560 200 150 420z" fill="#fff" opacity=".28"/></g><path d="{inn}" fill="none" stroke="#fff" stroke-opacity=".75" stroke-width="3"/>'
    s+='<g clip-path="url(#k)">'+''.join(sil2(k,x,y,w,(240,84,76),1) for k,x,y,w in((25,206,372,112),(0,312,372,122),(4,430,372,80),(48,492,372,128)))+'<linearGradient id="fdw" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="0"/><stop offset="1" stop-color="#fff" stop-opacity=".55"/></linearGradient><rect x="150" y="300" width="740" height="100" fill="url(#fdw)"/></g>'
    s+=T(184,500,'SMASH',152,'#fff',BK,24,sx=.96)
    s+=f'<circle cx="1110" cy="234" r="128" fill="{BK}"/><clipPath id="o"><circle cx="1110" cy="234" r="109"/></clipPath><g clip-path="url(#o)"><rect x="1000" y="120" width="220" height="230" fill="#9a4a06"/><g fill="none" stroke="#ff8a1c" stroke-width="34" transform="rotate(-18 1110 330)"><path d="M1000 235q110-100 220 0"/><path d="M1035 300q75-66 150 0"/><path d="M985 165q125-118 250 0"/></g></g>'
    s+='<g fill="none" stroke="#000" stroke-width="13" stroke-linecap="round"><path d="M1062 176q48-44 96 0"/><path d="M1080 200q30-26 60 0"/></g>'+CT(1110,0,T(1110,266,'PLAY',54,'#ffdcb4',a='middle',sx=1.1))+CT(1110,0,T(1110,323,'ONLINE',54,'#ffdcb4',a='middle',sx=1.1))
    a='M804 373H1210C1290 373 1336 410 1336 470Q1336 490 1331 502H675z';b='M812 388H1200C1262 388 1298 420 1298 470V485H1180H716z'
    s+=f'<path d="{a}" fill="{BK}" stroke="{BK}" stroke-width="8" stroke-linejoin="round"/><clipPath id="ta"><path d="{a}"/></clipPath><clipPath id="tc"><path d="{b}"/></clipPath><path d="{b}" fill="#3f6b0c"/>'+big((806,392,864,482),838,376,104,160,(142,219,18),'tc')+'<path d="{b}" fill="url(#vo)"/><path d="M1196 380H1330V500H1216Q1160 440 1196 380z" fill="{BK}" clip-path="url(#ta)"/><circle cx="1242" cy="437" r="62" fill="{BK}"/><circle cx="1242" cy="437" r="50" fill="#5d9611"/><g transform="translate(407 0)">'+icon(806,392,864,482,(0,0,0))+'</g>'+T(968,466,'SMASH TOUR',68,'#e4ffa6',a='middle',sx=1.02)
    a='M809 513H1385Q1375 616 1265 616H912z';b='M843 526H1333Q1318 600 1232 600H917z'
    s+=f'<path d="{a}" fill="{BK}" stroke="{BK}" stroke-width="8" stroke-linejoin="round"/><clipPath id="gc"><path d="{b}"/></clipPath><path d="{b}" fill="#0b4c80"/>'+big((915,528,966,580),905,470,190,194,(27,157,240),'gc')+'<path d="{b}" fill="url(#vo)"/><circle cx="1282" cy="562" r="0"/><g transform="translate(330 0)">'+'<clipPath id="gi"><path d="M898 528H966V596H919L898 572z"/></clipPath><g clip-path="url(#gi)">'+icon(898,528,966,596,(0,0,0))+'</g></g>'+T(1066,585,'GAMES &amp; MORE',52,'#b9e6ff',a='middle',sx=.98)
    def small(x,y,w,h,base,acc,name,col,ic,fs,ty,gb=None):
        k='s'+name[0];return f'<clipPath id="{k}"><path d="M{x+w*.2} {y}H{x+w-18}q18 0 18 18V{y+h}H{x}L{x+w*.12} {y+h*.2}q4-{h*.2} {w*.08}-{h*.2}z"/></clipPath><rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{base}" clip-path="url(#{k})"/>'+(big(gb,x+w*.30,y-h*.55,w*.95,h*2.1,acc,k) if gb else f'<circle cx="{x+w*.72}" cy="{y+h*.8}" r="{h*1.05}" fill="{acc}" clip-path="url(#{k})"/>')+f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="url(#vo)" clip-path="url(#{k})"/>'+ic+CT(x+w/2,0,T(x+w/2,ty,name,fs,col,sw=0,a='middle',sx=1.15))
    s+=small(600,552,164,76,'#571d73',(192,76,242),'CHALLENGES','#eec6ff',icon(636,558,726,624,(0,0,0)),36,667,(636,558,726,624))
    s+=small(826,641,118,34,'#0b666b',(23,201,207),'3DS','#b8fbfb',icon(866,641,906,673,(0,0,0)),32,707,(866,641,906,673))
    s+=small(980,641,118,34,'#145a18','#2fc437','HELP','#c1f7c0',Q(1039,658,27,'#000','#000',0),32,707)
    s+=f'<path d="M44 760H262L296 732H1190" fill="none"/><path d="M296 728H1168L1140 784H262L278 742q5-14 18-14z" fill="{BK}"/><path d="M0 828L52 778H280M1130 778L1200 736H1396L1456 812" stroke="{BK}" stroke-width="13" fill="none" stroke-linejoin="round"/>'
    s+=T(712,768,'Straight-up Smash! Play against CPU fighters or people in the same room.',30,'#d5dadd',sw=0,a='middle',c='l',sx=1.0)
    s+=f'<g fill="none" stroke="#5fb9c8" stroke-width="1.6" opacity=".75"><path d="M20 -8L88 104H290"/><path d="M842 90L878 47H1400L1430 -6"/><path d="M-2 819L49 771H272M1140 771L1203 729H1400L1462 806"/></g>'
    s+='<linearGradient id="vo" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".22"/><stop offset=".45" stop-color="#fff" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".38"/></linearGradient>'
    s=s.replace('<g fill="none" stroke="#000" stroke-width="13"','<circle cx="1110" cy="234" r="109" fill="url(#vo)"/><g fill="none" stroke="#000" stroke-width="13"',1)
    s+=LG(1316,676,.58)+hints(1130,17,(('A','#1f9e57','SELECT',112),('B','#c23038','BACK',0)))
    return s
def cssbg():
    s=D+f'<rect width="{W}" height="{H}" fill="#2a3f50"/><radialGradient id="cg"><stop offset="0" stop-color="#16283a"/><stop offset="1" stop-color="#3b5365"/></radialGradient><rect width="{W}" height="{H}" fill="url(#cg)"/><g stroke="#8fb0c2" stroke-opacity=".13" fill="none" stroke-width="2">'
    for r in(70,130,210,310,430,570,730,910): s+=f'<ellipse cx="728" cy="430" rx="{r*1.35}" ry="{r}"/>'
    for i in range(28):
        t=i/28*6.283;s+=f'<path d="M{728+60*np.cos(t):.0f} {430+45*np.sin(t):.0f}L{728+1300*np.cos(t):.0f} {430+960*np.sin(t):.0f}"/>'
    s+='</g>'
    s+='<g fill="#101f2e" opacity=".55">'+''.join(f'<path {t} d="M-20 170Q330 330 560 819H440Q300 470 -20 330zM-20 420Q190 520 330 819H200Q130 610 -20 540zM300 130Q560 300 700 640Q500 380 200 150z"/>' for t in('',f'transform="translate({W} 0) scale(-1 1)"'))+'</g>'
    s+=f'<rect width="{W}" height="{H}" fill="url(#tri)"/>'
    s+=aurora([(.74,-.10,.05,5.0,.2,40,CY,.40),(.79,.08,.05,5.6,2.2,28,VI,.36),(.71,-.05,.06,4.0,1.2,14,IC,.30)],8)+shards([(70,300,34,.55),(120,430,20,.5),(1370,280,30,.55),(1330,470,44,.45),(560,560,16,.7),(930,555,20,.7),(590,730,26,.5),(470,560,12,.6),(1010,640,14,.6)],9)+f'<rect width="{W}" height="{H}" fill="url(#vg)"/>'
    for x,w,o in((-60,60,.10),(60,26,.09),(170,90,.07),(330,18,.10),(470,44,.05)):
        for m in(0,1):
            tr=f'transform="translate({W} 0) scale(-1 1)"' if m else ''
            s+=f'<path {tr} d="M{x} 130h{w}L{x+w+430} 819h{-w}z" fill="#cfe6f0" opacity="{o}"/>'
    return s
def corner(): return f'<path d="M0 0H372L326 132H0z" fill="url(#gy)"/>'
def cell(k,_c={}):
    if k in _c: return _c[k]
    b=cv2.imread(f'h{k}.png',-1);al=cv2.GaussianBlur(b[...,3].astype(np.float32)/255,(0,0),2.2);al=np.clip((al-.5)*2.6+.42,0,1)
    fill=cv2.inpaint(b[...,:3],((b[...,3]<200)&(cv2.dilate(b[...,3],np.ones((9,9)))>0)).astype(np.uint8),3,cv2.INPAINT_TELEA).astype(np.float32)
    ol=np.clip((cv2.GaussianBlur(cv2.dilate(al,cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(11,11))),(0,0),1.2)-.3)*1.8,0,1)
    A=np.maximum(al,ol);c=fill*al[...,None]+np.array([16,10,4])*(1-al[...,None])
    _c[k]=uri(cv2.resize(np.dstack([np.clip(c,0,255),A*255]).astype(np.uint8),None,fx=.62,fy=.62,interpolation=cv2.INTER_AREA));return _c[k]
def sil2(k,x,y,w,col,o=1):
    a=cv2.imread(f'h{k}.png',-1)[...,3];ys,xs=np.where(a>128);a=a[ys.min():ys.max()+1,xs.min():xs.max()+1]
    a=cv2.copyMakeBorder(cv2.resize(a,None,fx=2,fy=2,interpolation=cv2.INTER_CUBIC),20,0,20,20,cv2.BORDER_CONSTANT).astype(np.float32)/255;a=np.clip((cv2.GaussianBlur(a,(0,0),6)-.5)*7+.5,0,1)
    im=np.zeros(a.shape+(4,),np.uint8);im[...,:3]=col[::-1];im[...,3]=a*255;hh=w*a.shape[0]/a.shape[1]
    return f'<image x="{x}" y="{y-hh}" width="{w}" height="{hh}" opacity="{o}" href="{uri(im)}"/>'
def css():
    s=cssbg()
    s+=f'<path d="M0 0H{W}V22H1010L980 40H384L372 60V0z" fill="{BK}"/><path d="M372 0H{W}V22H1010q-14 0-24 10t-22 8H400q-14 0-20 14L344 132H326z" fill="{BK}"/>'
    s+=f'<path d="M404 42H966q14 0 26-10t24-10H{W}V58H{W}L{W} 58H392z" fill="#3a6a70"/>'+corner()+f'<path d="M0 0H372L326 132H0z" fill="url(#tri)"/><path d="M196 96L250 46V74H356L336 132H250V146L196 96z" fill="{BK}" clip-path="url(#bkc)"/><clipPath id="bkc"><path d="M0 0H400V132H0z"/></clipPath>'+T(252,114,'BACK',32,'#eef3f5',sw=0,sx=1.12,sk=12)
    s+=f'<path d="M390 54H602L576 124H358z" fill="{BK}"/><path d="M397 62H588L568 116H371z" fill="#8a979c"/>'+SW(479,89,29)
    s+=f'<path d="M614 70H1376L1352 124H592z" fill="{BK}"/><path d="M622 76H1364L1346 118H604z" fill="#83b8ad"/><path d="M640 76l-16 42M652 76l-16 42M1338 76l-16 42M1350 76l-16 42" stroke="#15262b" stroke-width="4"/><rect x="676" y="74" width="108" height="46" fill="#b6c0c2"/><path d="M672 72V122L638 97zM788 72V122L822 97z" fill="#000"/>'+CT(730,0,T(730,115,'2',46,'#e8ecee',BK,8,a='middle',c='r'))+T(834,109,'-minute Smash!',34,'#0a0f12',sw=0,c='r',sx=1.0)
    s+=T(1312,109,'CUSTOM OFF',25,'#10383a',sw=0,a='end',sx=1.05)
    cw,sk,hh=86,36,69
    for k in range(57):
        r,c=divmod(k,12);x=(194 if r<4 else 194+1.5*cw)+c*cw;y=146+r*71;p=f'M{x+sk} {y}h{cw}l{-sk} {hh}h{-cw}z'
        s+=f'<clipPath id="c{k}"><path d="{p}"/></clipPath><path d="{p}" fill="url(#cel)"/><path d="M{x+cw*.9} {y+hh}l{sk} {-hh}h-{cw*.5}l{-sk} {hh}z" fill="#1d5b69" opacity=".35" clip-path="url(#c{k})"/>'
        if k<56: s+=f'<image clip-path="url(#c{k})" x="{x}" y="{y}" width="{cw+sk}" height="{hh}" preserveAspectRatio="none" href="{cell(k)}"/>'
        else: s+=Q(x+(sk+cw)/2,y+hh/2,48,'#ffe9a0',BK,4)
        s+=f'<path d="{p}" fill="none" stroke="{BK}" stroke-width="4.5"/><path d="{p}" fill="none" stroke="#5fb0bd" stroke-width="1" opacity=".6"/>'
        if k==37:   # la casilla elegida crece y sale del marco
            X0,Y0=x+(cw+sk)/2,y+hh/2;Z=1.24
            sel=f'<g transform="translate({X0} {Y0}) scale({Z}) translate({-X0} {-Y0})"><path d="{p}" fill="#ff5a4a" stroke="#ff5a4a" stroke-width="16" filter="url(#gw)" opacity=".9"/><path d="{p}" fill="#5c1016" stroke="#fff" stroke-width="8.5" stroke-linejoin="round"/><path d="{p}" fill="#6d141b" stroke="#ee2f37" stroke-width="4.5"/><path d="{p}" fill="url(#tri)"/><image clip-path="url(#c{k})" x="{x}" y="{y}" width="{cw+sk}" height="{hh}" preserveAspectRatio="none" href="{cell(k)}"/></g>'
    X0,Y0=194+1.5*cw+8*cw,146+4*71;p=f'M{X0+sk} {Y0}h{cw}l{-sk} {hh}h{-cw}z'
    s+=f'<path d="{p}" fill="none" stroke="#fff" stroke-width="7" opacity=".9"/><path d="{p}" fill="none" stroke="#7d8b93" stroke-width="3.5"/>'
    s+=sel
    for tx,ty,t,c1,c2 in((194+cw+8,146+3*71+hh+2,'P1','#e2363f','#7d1017'),(X0+cw+sk-12,Y0+2,'CPU','#93a1a9','#46525a')):
        s+=f'<circle cx="{tx}" cy="{ty+2}" r="19" fill="#000" opacity=".5"/><circle cx="{tx}" cy="{ty}" r="18.5" fill="#fff"/><circle cx="{tx}" cy="{ty}" r="16" fill="{c1}"/><circle cx="{tx}" cy="{ty}" r="12.5" fill="{c2}"/>'+CT(tx,0,T(tx,ty+6,t,16 if t=='P1' else 12,'#fff',sw=0,a='middle',sx=1.05))
    s+=stagefx(728,610)+LG(728,611,1.08)
    f=cv2.imread('fal3.png',-1)
    L=((100,'P1','#a62a30','Captain Falcon','PLAYER 1'),(462,'','','','NONE'),(800,'','','','NONE'),(1116,'CPU','#6d7276','Random','CPU'))
    s+=f'<rect y="764" width="{W}" height="30" fill="#0d1a22"/><rect y="792" width="{W}" height="27" fill="#56646c"/><path d="M0 794H{W}" stroke="#aab6bc" stroke-width="4"/>'
    for i,(x,t,col,nm,lb) in enumerate(L):
        if i in(1,2):
            n='P2' if i==1 else 'P3';X=x+97
            s+=f'<path d="M{x-6} 717H{x+200}L{x+180} 765H{x+14}z" fill="#04090c"/><linearGradient id="nn{i}" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2c4857"/><stop offset="1" stop-color="#13232c"/></linearGradient><path d="M{x+2} 722H{x+192}L{x+176} 760H{x+18}z" fill="url(#nn{i})" stroke="#5fb0bd" stroke-width="1.8"/><path d="M{x+2} 722H{x+192}L{x+176} 760H{x+18}z" fill="url(#tri)"/>'+CT(X,0,T(X,752,'NONE',30,'#dbe8ed','#0a1318',4,a='middle',sx=1.12))
            s+=f'<path d="M{X-31} 704H{X+31}L{X+23} 723H{X-23}z" fill="#04090c" stroke="#5fb0bd" stroke-width="1.6"/>'+CT(X,0,T(X,719.5,n,15,'#8fe6ec',sw=0,a='middle',sx=1.05));continue
        cx=x+122;pp=f'M{x+24} 514H{x+220}L{x+244} 538V704L{x+220} 728H{x+24}L{x} 704V538z'
        c1,c2,c3=('#d5323b','#4d0d13','#ff8078') if i==0 else ('#76838b','#1d272d','#c3d0d7')
        s+=f'<clipPath id="pc{i}"><path d="{pp}"/></clipPath><linearGradient id="pg{i}" x1="0" y1="0" x2=".6" y2="1"><stop offset="0" stop-color="{c1}"/><stop offset="1" stop-color="{c2}"/></linearGradient><path d="{pp}" fill="#000" opacity=".5" transform="translate(6 7)"/><path d="{pp}" fill="url(#pg{i})"/><g clip-path="url(#pc{i})"><rect x="{x}" y="514" width="244" height="214" fill="url(#tri)"/>'+ring(cx,622,104,c3,.30)+f'<path d="M{x-10} 700L{x+254} 540v44L{x+40} 728z" fill="#fff" opacity=".12"/>'
        if i==0:
            q=f[:,300:930];e=q.copy();e[...,:3]=(130,120,255);u1,u2=uri(e),uri(q);hh2=244*512/630
            s+=f'<image x="{x-46}" y="512" width="{244*1.18:.0f}" height="{hh2*1.18:.0f}" preserveAspectRatio="none" href="{u1}" opacity=".30"/><image x="{x+4}" y="528" width="236" height="{236*512/630:.0f}" preserveAspectRatio="none" href="{u2}"/>'
        else: s+=Q(cx,601,122,'#f2f7f8','#10181d',8)
        s+=f'<linearGradient id="ps" x1="0" y1="0" x2="0" y2="1"><stop offset=".62" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".78"/></linearGradient><rect x="{x}" y="514" width="244" height="214" fill="url(#ps)"/></g><path d="{pp}" fill="none" stroke="#070c0f" stroke-width="7"/><path d="{pp}" fill="none" stroke="{c3}" stroke-width="2.4"/>'
        s+=f'<path d="M{x+8} 522L{x+24} 506H{x+82}L{x+70} 544H{x+8}z" fill="#070c0f"/>'+CT(x+41,0,T(x+41,538,t,28,'#fff',sw=0,a='middle',sx=1.05),52)
        s+=CT(cx,0,SC(cx,704,nm,35,'#fff','#000','middle'),222)
        pl='#a3222a' if i==0 else '#7d898f'
        s+=f'<path d="M{x+10} 717H{x+234}L{x+214} 765H{x+30}z" fill="#070c0f"/><path d="M{x+18} 722H{x+226}L{x+210} 760H{x+34}z" fill="{pl}" stroke="{c3}" stroke-width="2"/><path d="M{x+18} 722H{x+226}L{x+218} 741H{x+26}z" fill="#fff" opacity=".18"/>'+CT(cx,0,T(cx,753,lb,31,'#fff','#10181d',5,a='middle',sx=1.1))
        if i==3: s+=CT(x+190,0,T(x+190,750,'LV.3',20,'#0c1418',sw=0,a='middle',sx=1.05))
    s+=f'<g fill="none" stroke="#7fd3dd" stroke-width="1.6" opacity=".7"><path d="M0 134H338L378 40"/><path d="M400 60H{W}"/></g>'
    s+=hints(580,806,(('A','#1f9e57','SELECT',112),('B','#c23038','BACK',98),('Y','#c79a1c','COLOR',0)))
    return s
def cut(x,y,w,h,c=11): return f'M{x+c} {y}H{x+w}V{y+h-c}L{x+w-c} {y+h}H{x}V{y+c}z'
def sss():
    s=D+'<linearGradient id="sg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#0c3363"/><stop offset=".55" stop-color="#0d4a63"/><stop offset="1" stop-color="#0b3d42"/></linearGradient>'+f'<rect width="{W}" height="{H}" fill="url(#sg)"/>'
    s+=f'<pattern id="q" width="34" height="40" patternUnits="userSpaceOnUse" patternTransform="skewX(-8)"><rect x="3" y="3" width="26" height="31" fill="#2d8fa2" opacity=".28"/></pattern><linearGradient id="qm" x1="0" y1="0" x2="0" y2="1"><stop offset=".40" stop-color="#000"/><stop offset=".62" stop-color="#fff"/></linearGradient><mask id="mm"><rect width="{W}" height="{H}" fill="url(#qm)"/></mask><rect width="{W}" height="{H}" fill="url(#q)" mask="url(#mm)"/>'
    s+=aurora([(.42,-.34,.06,5.0,.4,44,CY,.46),(.50,-.30,.06,5.8,1.7,28,VI,.44),(.36,-.28,.05,4.4,2.6,14,IC,.30)],12)+f'<rect width="{W}" height="{H}" fill="url(#vg)"/>'
    s+='<g fill="#0d2f73" opacity=".6"><path d="M1290 250H1456V390H1300z"/><path d="M1300 470H1456V600H1312z"/><path d="M0 214H40L66 300H0z"/><path d="M0 470H150L138 590H0z"/></g>'+ring(1390,560,150,'#7fe6f0',.10)+ring(66,620,120,'#7fe6f0',.10)
    # esquina BACK y marco superior de Legacy TE
    s+=f'<path d="M0 0H{W}V10H980q-14 0-24 8t-22 8H372q-28 0-30 26L338 100Q334 128 312 150L286 174Q272 190 250 190H0z" fill="{BK}"/><path d="M0 0H350Q332 14 332 40V84Q332 104 316 118L262 166Q246 180 224 180H0z" fill="url(#gy)"/><path d="M0 0H350Q332 14 332 40V84Q332 104 316 118L262 166Q246 180 224 180H0z" fill="url(#tri)"/>'
    s+=f'<path d="M0 196H254Q276 194 292 180L318 156Q340 134 344 104L348 54Q350 34 372 32H934q16 0 26-9t22-9H{W}" fill="none" stroke="#7fd3dd" stroke-width="1.8" opacity=".75"/>'
    s+=f'<g transform="translate(212 58) rotate(45)"><path d="M-4 0L46 -40V-18H126V18H46V40z" fill="{BK}"/>'+T(50,12,'BACK',30,'#dfe5e8',sw=0,sx=1.15)+'</g>'
    s+=SC(1404,72,'STAGE SELECT',48,'#f2f7f8','#07222b','end',sw=8)+f'<path d="M1116 84H1398L1394 91H1112z" fill="url(#lt)"/>'+T(1394,118,'SMASH  /  2 MIN.  /  40 STAGES',21,'#9fdfe6','#07222b',4,a='end',sk=12)
    # vista previa: mosaico de escenarios con el ? en el mismo eje que el titulo
    fx,fy,fw,fh=392,100,672,232;C=728;pf=cut(fx,fy,fw,fh+66,22)
    s+=f'<path d="{cut(fx-9,fy-9,fw+18,fh+84,26)}" fill="#25c4d8" filter="url(#gs)" opacity=".45"/><path d="{cut(fx-8,fy-8,fw+16,fh+82,25)}" fill="{BK}"/><clipPath id="fr"><path d="{pf}"/></clipPath><g clip-path="url(#fr)"><rect x="{fx}" y="{fy}" width="{fw}" height="{fh}" fill="#04141c"/>'
    pick=[2,12,36,4,20,37,38,3,15,6,16,8,11,22,30,24,33,14,19,9,39,13,17,31];cw2,ch2,sl=102,fh/3,26
    for i,k in enumerate(pick):
        r,c=divmod(i,8);x=fx-34+c*cw2+(r-1)*-sl;y=fy+r*ch2;P=f'M{x+sl} {y+1.5}h{cw2-3}l{-sl} {ch2-3}h{-(cw2-3)}z'
        s+=f'<clipPath id="mo{i}"><path d="{P}"/></clipPath><image clip-path="url(#mo{i})" x="{x}" y="{y}" width="{cw2+sl}" height="{ch2}" preserveAspectRatio="xMidYMid slice" href="{uri(cv2.imread(f"g{k}.jpg"),".jpg")}"/>'
    s+=f'<radialGradient id="pvg" gradientUnits="userSpaceOnUse" cx="{C}" cy="{fy+fh/2}" r="330" gradientTransform="translate(0 {(fy+fh/2)*.35}) scale(1 .65)"><stop offset="0" stop-color="#021019" stop-opacity=".93"/><stop offset=".42" stop-color="#04202e" stop-opacity=".74"/><stop offset="1" stop-color="#04202e" stop-opacity=".12"/></radialGradient><rect x="{fx}" y="{fy}" width="{fw}" height="{fh}" fill="url(#pvg)"/>'
    s+=ring(C,fy+fh/2,102,'#6fe9f2',.55)+f'<g filter="url(#gs)" opacity=".9">{Q(C,fy+fh/2,146,"#25c4d8","#25c4d8",10)}</g>'+Q(C,fy+fh/2,146,'#ffffff','#04141c',9)
    yb=fy+fh;s+=f'<rect x="{fx}" y="{yb}" width="{fw}" height="66" fill="#06161d"/><rect x="{fx}" y="{yb}" width="{fw}" height="66" fill="url(#tri)"/><path d="M{fx} {yb}h118l-28 66h-90zM{fx+fw} {yb}h-118l28 66h90z" fill="#0f6d9c"/><path d="M{fx+124} {yb}h12l-28 66h-12zM{fx+fw-124} {yb}h-12l28 66h12z" fill="#2bc4d6"/><rect x="{fx}" y="{yb-1.5}" width="{fw}" height="3.5" fill="#2bc4d6"/></g><path d="{pf}" fill="none" stroke="#bff3f8" stroke-width="1.8" opacity=".8"/>'
    s+=ring(fx+48,yb+33,22,'#e8fbfd',1)+ring(fx+fw-48,yb+33,22,'#e8fbfd',1)+CT(C,0,SC(C,yb+50,'Random Stage',46,'#fff','#000','middle',sw=8))
    # duelo
    s+=LG(190,260,.80)
    for q,(cx,c1,c2,ln,tg) in enumerate(((94,'#e2363f','#4a0b11','#ff8d86','P1'),(306,'#8796a0','#1d282e','#d5e0e6','CPU'))):
        x=cx-74;P=f'M{x+34} 334H{x+148}L{x+114} 408H{x}z'
        s+=f'<linearGradient id="dl{q}" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="{c1}"/><stop offset="1" stop-color="{c2}"/></linearGradient><clipPath id="vs{q}"><path d="{P}"/></clipPath><path d="{P}" fill="url(#dl{q})" stroke="#04080a" stroke-width="9"/><path d="{P}" fill="url(#tri)"/>'
        s+=(f'<image clip-path="url(#vs0)" x="{x+5}" y="329" width="138" height="81" preserveAspectRatio="none" href="{cell(37)}"/>' if q==0 else Q(cx,371,54,'#f2f7f8','#10181d',4))+f'<path d="{P}" fill="none" stroke="{ln}" stroke-width="2.4"/>'
        s+=f'<path d="M{x+1} 392h50l-9 21h-50z" fill="#04080a" stroke="{ln}" stroke-width="1.6"/>'+CT(x+21,0,T(x+21,409,tg,17,'#fff',sw=0,a='middle',sx=1.05))
    s+=CT(200,0,T(200,386,'VS',44,'url(#gol)',BK,10,a='middle',sx=1.05,sk=12))
    # forma del escenario
    s+=SC(1396,172,'Stage Form',27,'#f2f7f8','#07222b','end',sw=6)
    for i,(ch,col,t,on) in enumerate((('A','#1f9e57','NORMAL',1),('X','#2f6fd0','OMEGA',0),('Y','#c79a1c','MY MUSIC',0))):
        x,y=1112-i*0,186+i*50;P=f'M{x+18} {y}H1398L1380 {y+40}H{x}z'
        if on: s+=f'<path d="{P}" fill="#25c4d8" filter="url(#gw)" opacity=".8"/>'
        s+=f'<path d="{P}" fill="{BK}" stroke="{BK}" stroke-width="7" stroke-linejoin="round"/><path d="{P}" fill="{"#128aa0" if on else "#173a46"}"/><path d="{P}" fill="url(#tri)"/><path d="M{x+18} {y}H1398L1389 {y+20}H{x+9}z" fill="#fff" opacity="{.2 if on else .07}"/><path d="{P}" fill="none" stroke="{"#d8fbff" if on else "#4f8592"}" stroke-width="1.8"/>'+btn(x+37,y+20,ch,col)+T(x+66,y+31,t,29,'#fff' if on else '#a9c3ca',BK,5 if on else 0,sx=1.12)
    s+=shards([(40,470,26,.55),(110,690,20,.5),(130,455,12,.5),(1112,372,14,.6),(1400,372,22,.6),(1420,650,26,.5),(1348,440,14,.6)],14)
    # parrilla con esquinas cortadas
    gx,gy,sx_,sy_,w,h=170,419,112,75,106,68
    s+=f'<path d="{cut(gx-12,gy-11,sx_*10+18,sy_*4+15,20)}" fill="#03121a" opacity=".72"/><path d="{cut(gx-12,gy-11,sx_*10+18,sy_*4+15,20)}" fill="none" stroke="#3aa9b8" stroke-width="1.5" opacity=".7"/>'
    for k in range(40):
        r,c=divmod(k,10);x=gx+c*sx_;y=gy+r*sy_;P=cut(x,y,w,h)
        s+=f'<clipPath id="st{k}"><path d="{P}"/></clipPath><image clip-path="url(#st{k})" x="{x}" y="{y}" width="{w}" height="{h}" preserveAspectRatio="none" href="{uri(cv2.imread(f"g{k}.jpg"),".jpg")}"/><path d="M{x} {y}H{x+w}L{x} {y+h*.62}z" fill="#fff" opacity=".07" clip-path="url(#st{k})"/><path d="{P}" fill="none" stroke="#020608" stroke-width="5"/><path d="{P}" fill="none" stroke="#6fb9c4" stroke-width="1.3" opacity=".85"/>'
    # barra inferior
    s+=f'<path d="M0 768H{W}V819H0z" fill="#04161c" opacity=".75"/><path d="M0 794H{W}" stroke="#7f979c" stroke-width="4"/>'
    tabs=[('RANDOM',168,560,'#0f6d9c'),('EXTRA',566,760,'#2f5f6a'),('NORMAL',766,1000,'#5a32ad'),('CUSTOM',1006,1220,'#2f5f6a')]
    s+=f'<path d="M160 726H1300L1274 785H134z" fill="{BK}"/>'
    for t,a0,a1,col in tabs:
        P=f'M{a0} 733H{a1}L{a1-20} 778H{a0-20}z';cx=(a0+a1)/2-10
        g=f'<path d="{P}" fill="{col}"/><path d="{P}" fill="url(#tri)"/><path d="M{a0} 733H{a1}L{a1-10} 755H{a0-10}z" fill="#fff" opacity=".13"/>'+CT(cx,0,T(cx,771,t,37,'#fff',BK,5 if t!='RANDOM' else 7,a='middle',sx=1.2))
        if t=='RANDOM': last=f'<path d="{P}" fill="#ff5a4a" stroke="#ff5a4a" stroke-width="16" filter="url(#gw)"/><path d="{P}" fill="{col}" stroke="#fff" stroke-width="9" stroke-linejoin="round"/>'+g+f'<path d="{P}" fill="none" stroke="#ee2f37" stroke-width="4.5"/>'+f'<circle cx="{a0+4}" cy="733" r="20" fill="#fff"/><circle cx="{a0+4}" cy="733" r="17" fill="#a3161d"/>'+ring(a0+4,733,13.5,'#fff',1)
        else: s+=g
    s+=last+'<path d="M1238 741L1276 755.5L1231 770z" fill="#fff"/>'
    s+=hints(580,806,(('A','#1f9e57','SELECT',112),('B','#c23038','BACK',98),('+','#5d6b73','RANDOM',0)))
    return s
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome');g=b.new_page(viewport={'width':W,'height':H},device_scale_factor=2560/1456)
    for n,f in(('m1',main),('m2',css),('m3',sss)):
        g.set_content(f'<style>{CSS}</style><svg width="{W}" height="{H}" viewBox="0 0 {W} {H}">{f()}</svg>');g.evaluate('document.fonts.ready');g.wait_for_timeout(500);g.evaluate(JS);g.wait_for_timeout(100);g.screenshot(path=n+'.png')

    for i,(o,l,t,out) in enumerate((('o1.jpg','l1.jpg','MAIN MENU','1-menu-principal'),('o2.png','l2b.jpg','CHARACTER SELECT','2-seleccion-personaje'),('o3.jpg','l3.jpg','STAGE SELECT','3-seleccion-escenario'))):
        im=[uri(cv2.imread(q),e) for q,e in((o,'.jpg'),(l,'.jpg'),(f'm{i+1}.png','.png'))]
        g2=b.new_page(viewport={'width':3240,'height':740},device_scale_factor=1.4)
        q=''.join(f'<image x="{20+k*1073}" y="76" width="1053" height="592" href="{u}"/>'+T(20+k*1073,56,n,44,c,sx=1.1)+T(20+k*1073,714,d,30,'#c3ccd2',sw=0,c='l',sx=1) for k,(u,n,c,d) in enumerate(zip(im,('ORIGINAL','LEGACY TE','OURS'),('#fff','#fff','#5fe0e4'),('Smash 4 v304, no mods','Legacy TE 2.5 running in Dolphin','Design proposal v9, not in the game yet'))))
        g2.set_content(f'<style>{CSS} body{{width:3240px;height:740px;background:#0b1319}}</style><svg width="3240" height="740">{q}{T(3219,54,t,34,"#c3ccd2",sw=0,a="end")}</svg>')
        g2.evaluate('document.fonts.ready');g2.wait_for_timeout(500);g2.screenshot(path=f'/mnt/user-data/outputs/{out}.png');g2.close()
