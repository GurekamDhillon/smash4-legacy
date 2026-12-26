import * as T from 'three'

// The path is a visual index. Only the surrounding HTML reports completion.
export function create(view,context,colors,links,selected){
  const canvas=context.canvas
  const renderer=new T.WebGLRenderer({canvas,context,alpha:true,antialias:true,powerPreference:'low-power'})
  const scene=new T.Scene(), camera=new T.OrthographicCamera(-11,11,4,-4,.1,100)
  const root=new T.Group(), v=(x=0,y=0,z=0)=>new T.Vector3(x,y,z)
  scene.add(root)
  camera.position.set(0,18,16)
  camera.lookAt(0,0,0)
  const sun=new T.DirectionalLight(0xfff3df,3.8)
  sun.position.set(-6,15,4)
  const rim=new T.DirectionalLight(0x3fa9ff,4)
  rim.position.set(1,1,-8)
  scene.add(new T.HemisphereLight(0xc4eaff,0x654bd9,1.55),sun,rim)
  const shine=(color,opacity=1)=>new T.MeshBasicMaterial({color,opacity,transparent:opacity<1,depthWrite:opacity>=1})
  const enamel=color=>new T.MeshStandardMaterial({color,roughness:.27,metalness:.36})
  const mesh=(parent,geo,mat,x=0,y=0,z=0)=>{
    const m=new T.Mesh(geo,mat);m.position.set(x,y,z);parent.add(m);return m
  }
  const dark=enamel(0x152c64), ink=enamel(0x243983), ice=shine(0xcaffff)
  const ringGeo=new T.TorusGeometry(1.04,.039,6,36)
  const ring=(group,mat,k,h)=>{
    const r=mesh(group,ringGeo,mat,0,h);r.rotation.x=-Math.PI/2;r.scale.setScalar(k);return r
  }
  const base=new T.CylinderGeometry(1.08,.82,.48,8), face=new T.CylinderGeometry(.88,1.03,.2,8)
  const coin=new T.CylinderGeometry(1.045,1.03,.13,8)
  // A small faceted trophy at the last platform.
  const cup=new T.Group(), gold=enamel(0xffad2a), glint=shine(0xffec8a)
  mesh(cup,new T.CylinderGeometry(.48,.16,.55,10),gold,0,.55)
  mesh(cup,new T.CylinderGeometry(.09,.09,.22,8),gold,0,.2)
  mesh(cup,new T.CylinderGeometry(.17,.36,.13,10),gold,0,.075)
  for(const side of [-1,1])mesh(cup,new T.TorusGeometry(.2,.052,7,16),gold,side*.42,.59)
  ring(cup,glint,.46,.837)
  const pods=colors.map((color,i)=>{
    const group=new T.Group(), accent=shine(color), crystal=enamel(color)
    root.add(group)
    mesh(group,base,dark,0,-.42)
    mesh(group,coin,accent,0,-.14)
    mesh(group,face,ink,0,.01)
    const halo=ring(group,accent,1,.025)
    const pulse=ring(group,shine(color,.5),1.19,.05)
    const gem=i===9?cup:mesh(group,new T.OctahedronGeometry(.39),crystal)
    if(i===9)group.add(cup)
    else {gem.scale.y=1.36;gem.rotation.z=Math.PI*.09}
    ring(group,ice,.55,.15)
    return {group,pulse,gem,halo}
  })
  const sparkleGeo=new T.BufferGeometry()
  const points=new Float32Array(310*3)
  for(let i=0;i<points.length;i++)points[i]=(Math.random()-.5)*[26,3,20][i%3]
  sparkleGeo.setAttribute('position',new T.BufferAttribute(points,3))
  const dust=new T.Points(sparkleGeo,new T.PointsMaterial({size:.065,color:0x65dfff,transparent:true,opacity:.86}))
  dust.position.y=-2;root.add(dust)
  const lane=new T.Group()
  root.add(lane)
  const lines=[[-.59,.054,shine(0x0bd9ff)],[-.5,.016,ice],[.59,.054,shine(0xc060ff)],[.5,.016,ice],[0,.025,shine(0x448efa)]]
  const comets=new T.InstancedMesh(new T.SphereGeometry(1,6,5),ice,50)
  const temp=new T.Object3D()
  comets.frustumCulled=false
  root.add(comets)
  const bits=new T.InstancedMesh(new T.BoxGeometry(.14,.075,.12),shine(0xffffff),38)
  bits.frustumCulled=false
  for(let i=0;i<bits.count;i++)bits.setColorAt(i,new T.Color(colors[i%10]))
  root.add(bits)
  let path, span=0, aspect=0, now=0, last=0, burst=0, handle=0, running=false, tx=0, ty=0
  const trackPoint=(t,offset,y=0)=>{
    const dir=path.getTangentAt(t)
    return path.getPointAt(t).add(v(-dir.z*offset,y,dir.x*offset))
  }
  function layout(){
    const width=view.clientWidth,height=view.clientHeight
    if(width<1||height<1)return
    renderer.setPixelRatio(Math.min(devicePixelRatio,1.4))
    renderer.setSize(width,height,false)
    if(aspect===height/width){draw();return}
    aspect=height/width;span=22*aspect
    camera.top=span/2;camera.bottom=-span/2;camera.updateProjectionMatrix()
    const depth=span*.305
    const stops=pods.map(({group},i)=>{
      const j=i<5?i:9-i, side=i<5?1:-1
      group.position.set((j-2)*4.04,-.25+.19*Math.sin(i*2),side*depth+Math.sin(j*2.13)*Math.min(.38,depth*.13))
      return group.position.clone().add(v(0,-.3))
    })
    stops.splice(5,0,v(9.6,-.5,depth*.61),v(9.97,-.46,0),v(9.59,-.61,-depth*.61))
    path=new T.CatmullRomCurve3(stops,false,'centripetal')
    for(const m of [...lane.children]){lane.remove(m);m.geometry.dispose()}
    const strip=[],index=[]
    for(let i=0;i<=200;i++){
      for(const offset of [-.6,.6])strip.push(...trackPoint(i/200,offset,-.03).toArray())
      if(i){const j=i*2;index.push(j-2,j-1,j,j,j-1,j+1)}
    }
    const g=new T.BufferGeometry()
    g.setAttribute('position',new T.Float32BufferAttribute(strip,3));g.setIndex(index);g.computeVertexNormals()
    dark.side=T.DoubleSide;mesh(lane,g,dark)
    for(const [offset,radius,material] of lines){
      const p=Array.from({length:145},(_,i)=>trackPoint(i/144,offset))
      mesh(lane,new T.TubeGeometry(new T.CatmullRomCurve3(p),150,radius,6,false),material)
    }
    draw()
  }
  const target=v()
  function draw(){
    if(!path)return
    root.rotation.y+=(tx*.038-root.rotation.y)*.12
    root.rotation.x+=(ty*.046-root.rotation.x)*.12
    dust.position.x=Math.sin(now*.35)*.85
    dust.position.y=-1.6+Math.sin(now*.6)*.42
    pods.forEach(({gem,halo,pulse},i)=>{
      const chosen=i===selected
      gem.rotation.y=now*(chosen?2:1.05)+i
      gem.position.y=(i===9?.24:.77)+Math.sin(now*2.65+i)*.093+(chosen?.19:0)
      const f=(now*.84+i*.12)%1
      pulse.scale.setScalar(1+f*(chosen?.72:.32))
      pulse.material.opacity=(1-f)*(chosen?.98:.43)
      halo.scale.setScalar(chosen?1.11:1)
    })
    for(let i=0;i<50;i++){
      const row=Math.floor(i/10),tail=i%10
      const t=(now*.098+row*.2-tail*.0021+1)%1
      temp.position.copy(trackPoint(t,row%2?.33:-.3,.11))
      temp.scale.setScalar((10-tail)*.011);temp.updateMatrix();comets.setMatrixAt(i,temp.matrix)
    }
    comets.instanceMatrix.needsUpdate=true
    bits.visible=burst>0
    if(burst>0){
      const a=1-burst
      for(let i=0;i<bits.count;i++){
        const r=a*(1.6+i%5*.36), w=i*2.4
        temp.position.copy(pods[selected].group.position).add(v(Math.sin(w)*r,.45+a*(4.6+i%7*.46)-6*a*a,Math.cos(w)*r))
        temp.rotation.set(w+a*5,i+a*9,w)
        temp.scale.setScalar(burst*1.5);temp.updateMatrix();bits.setMatrixAt(i,temp.matrix)
      }
      bits.instanceMatrix.needsUpdate=true
    }
    renderer.render(scene,camera)
    pods.forEach(({group},i)=>{
      target.set(0,.27,0).applyMatrix4(group.matrixWorld).project(camera)
      links[i].style.transform='translate3d('+Math.round((target.x+1)*canvas.clientWidth/2)+'px,'+Math.round((1-target.y)*canvas.clientHeight/2)+'px,0) translate(-50%,-50%)'
    })
  }
  function tick(time){
    if(!running)return
    handle=requestAnimationFrame(tick)
    const dt=time-last
    if(dt<32)return
    last=time;now+=Math.min(.05,dt/1000);burst=Math.max(0,burst-dt/800)
    draw()
  }
  function play(on){
    if(running===on)return
    running=on
    if(on){last=performance.now();handle=requestAnimationFrame(tick)}
    else cancelAnimationFrame(handle)
  }
  view.addEventListener('pointermove',e=>{
    const b=view.getBoundingClientRect()
    tx=(e.clientX-b.left)/b.width*2-1;ty=(e.clientY-b.top)/b.height*2-1
  },{passive:true})
  view.addEventListener('pointerleave',()=>{tx=ty=0})
  new ResizeObserver(layout).observe(view)
  layout()
  return {play,select(i){if(selected!==i){selected=i;burst=running?1:0;if(!running)draw()}}}
}
