exec(open('pre.py').read())  # pre.py = menus_v9.py up to 'with sync_playwright' plus a page() helper
import json,sys
K=sys.argv[1]
r=lambda a,b:list(range(a,b+1))
A={
'main-menu':(main,{
 'background':(r(1,5),'',1),'frame':(r(6,10)+[78,79,80,82],'',0),'title-bar':(r(11,16),'',0),'notices-button':(r(17,22),'',0),
 'smash-button-selected':(r(24,33),'',0),'smash-button-plain':([28,30,33],'',0),'smash-button-plate-only':([28,30],'',0),
 'online-button':(r(34,40),'',0),'smash-tour-button':(r(41,51),'',0),'games-button':(r(52,59),'',0),'small-buttons-base':([23],'',0),
 'challenges-button':(r(61,65),'',0),'3ds-button':(r(67,71),'',0),'help-button':(r(73,77),'',0),'description-text':([81],'',0),'logo-small':([84],'',0),'button-hints':(r(85,200),'',0)}),
'character-select':(css,{
 'background':(r(1,19),'',1),'top-frame-and-back':(r(20,27)+[469],'',0),'mode-plate':(r(28,30),'',0),'rule-bar':(r(31,38),'',0),'rule-bar-empty':([31,32,33,34],'',0),
 'cell-empty':([40,41,43,44],'',0),'cell-random':(r(376,380),'',0),'cell-frame-cpu':([381,382],'',0),'cell-selected-p1':([383],'image',0),
 'token-p1':(r(384,388),'',0),'token-cpu':(r(389,393),'',0),'logo-energy-back':(r(395,421),'',0),'logo':([422],'',0),'bottom-bar':(r(423,425),'',0),
 'panel-p1-empty':(r(428,434)+r(436,438),'image',0),'panel-p1-label':([439],'',0),'panel-cpu-random':(r(456,468),'',0),'panel-cpu-empty':([456,457,459,460,461,464,465,466],'',0),
 'slot-none-p2':(r(440,446),'',0),'slot-none-p3':(r(447,453),'',0),'button-hints':(r(470,520),'',0)}),
'stage-select':(sss,{
 'background':(r(2,11),'',1),'top-frame-and-back':(r(12,16),'',0),'title':(r(17,19),'',0),'preview-frame-random':([20,21,23,24,25,26,27],'image',0),'preview-frame-empty-name':([20,21,24,25,26],'',0),
 'logo':([28],'',0),'vs-card-p1-empty':([31,32,34,35,36],'',0),'vs-card-cpu-random':(r(39,44),'',0),'vs-text':([45],'',0),
 'form-title':([46],'',0),'form-normal-on':(r(47,57),'',0),'form-omega-off':(r(58,67),'',0),'form-music-off':(r(68,77),'',0),
 'grid-plate':([79,80],'',0),'thumb-frame':([83,84,85],'',0),'bottom-bar':(r(281,283),'',0),'tab-extra':(r(284,287),'',0),'tab-normal':(r(288,291),'',0),'tab-custom':(r(292,295),'',0),
 'tab-random-selected':(r(296,302),'',0),'cursor-emblem':(r(303,305),'',0),'next-page-arrow':([306],'',0),'button-hints':(r(307,400),'',0)})}
out={'design_size':[W,H],'png_scale':round(2560/W,5),'note':'x,y,w,h are in design units (1456x819). Multiply by png_scale for 2560x1440, by 1.31868 for 1920x1080, by 0.87912 for 1280x720. Boxes include glows and shadows.','assets':{}}
def crop(buf):
    im=cv2.imdecode(np.frombuffer(buf,np.uint8),-1)
    if im.shape[2]==3: return im,0,0
    al=im[...,3]>3;ys=np.where(al.any(1))[0];xs=np.where(al.any(0))[0]
    if not len(ys): return None
    y0,y1,x0,x1=max(ys[0]-2,0),ys[-1]+3,max(xs[0]-2,0),xs[-1]+3;return im[y0:y1,x0:x1],x0,y0
with sync_playwright() as p:
    b=p.chromium.launch(executable_path='/usr/bin/google-chrome')
    for menu,(fn,items) in A.items():
        g=page(b,fn());out['assets'][menu]={}
        for n,(ix,hide,opq) in items.items():
            g.evaluate('''([ix,hide])=>{const S=document.querySelector('svg'),K=new Set(ix);[...S.children].forEach((e,i)=>{if(!['defs','clipPath','linearGradient','radialGradient','pattern','mask'].includes(e.tagName))e.style.display=K.has(i)?'':'none'});S.querySelectorAll('g image').forEach(e=>e.style.display=hide?'none':'')}''',[ix,hide])
            c=crop(g.screenshot(omit_background=True))
            assert c is not None,(menu,n)
            im,x,y=c;cv2.imwrite(f'{K}/2-layers/{menu}/{n}.png',im);q=2560/W
            out['assets'][menu][n]=dict(file=f'2-layers/{menu}/{n}.png',x=round(x/q,1),y=round(y/q,1),w=round(im.shape[1]/q,1),h=round(im.shape[0]/q,1))
        g.close()
    # vectores independientes
    D1=D
    svg=lambda w,h,body:f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w*2}" height="{h*2}">{D1}{body}</svg>'
    open(K+'/3-vector/logo.svg','w').write(svg(520,220,LG(260,110,1.08)));open(K+'/3-vector/emblem-white.svg','w').write(svg(300,300,ring(150,150,100,'#ffffff',1)));open(K+'/3-vector/emblem-teal.svg','w').write(svg(300,300,ring(150,150,100,'#25c4d8',1)))
    open(K+'/3-vector/question-mark.svg','w').write(svg(140,180,Q(70,90,150,'#ffffff','#04141c',9)))
    x=0;L=''
    for ch in 'LEGACYSMH': L+=f'<path transform="translate({20+x} 20)" fill="#111" fill-rule="evenodd" d="{GL[ch][1]}"/>';x+=GL[ch][0]+24
    open(K+'/3-vector/letters-upright.svg','w').write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {x+30} 140" width="{x+30}" height="140">{L}</svg>')
    g=b.new_page(viewport={'width':1100,'height':640});h=''.join(f'<div style="display:inline-block;margin:8px"><img src="data:image/svg+xml;base64,{base64.b64encode(open(K+"/3-vector/"+f,"rb").read()).decode()}" height="150"></div>' for f in('logo.svg','emblem-white.svg','emblem-teal.svg','question-mark.svg','letters-upright.svg'))
    g.set_content(f'<body style="background:#567">{h}</body>');g.wait_for_timeout(400);g.screenshot(path='vec.png')
json.dump(out,open(K+'/2-layers/layout.json','w'),indent=1)
# hoja de control
for menu in A:
    ims=[cv2.imread(f"{K}/2-layers/{menu}/{n}.png",-1) for n in A[menu][1]];T=[]
    for im,n in zip(ims,A[menu][1]):
        c=np.full((190,300,3),(130,90,150),np.uint8);s=min(290/im.shape[1],155/im.shape[0]);i2=cv2.resize(im,(max(1,int(im.shape[1]*s)),max(1,int(im.shape[0]*s))),interpolation=3)
        if i2.ndim==3 and i2.shape[2]==4: a=i2[...,3:]/255.;h,w=i2.shape[:2];c[5:5+h,5:5+w]=(i2[...,:3]*a+c[5:5+h,5:5+w]*(1-a))
        cv2.putText(c,n,(4,182),0,.5,(255,255,255),1,cv2.LINE_AA);T.append(c)
    while len(T)%6: T.append(np.zeros_like(T[0]))
    cv2.imwrite(f'ck_{menu}.jpg',np.vstack([np.hstack(T[i:i+6]) for i in range(0,len(T),6)]))
