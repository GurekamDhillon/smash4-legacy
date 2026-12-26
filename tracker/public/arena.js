// Position the same keyboard-accessible links on the WebGL track or a low-power map.
export function circuit(colors,icon){
  const el=id=>document.getElementById(id)
  const view=el('course-view'), controls=el('motion-toggle'), reduced=matchMedia('(prefers-reduced-motion: reduce)')
  let current=0, stages, scene, loaded=false, onScreen=false, playing=!reduced.matches
  try{playing=playing&&localStorage.getItem('legacy-motion')!=='off'}catch{}
  const active=()=>onScreen&&!document.hidden&&playing
  function focus(i){
    if(!stages)return
    current=i
    const stage=stages[i], count=stage.checks.filter(c=>c.state==='pass').length
    const first=stage.checks.filter(c=>c.state==='blocked').length
    const busy=stage.checks.filter(c=>c.state==='active').length
    el('pit').style.setProperty('--cp',colors[i])
    el('pit-icon').innerHTML=icon(stage.id)
    el('pit-cap').textContent='CP '+String(i+1).padStart(2,'0')+' / 10'
    el('pit-name').textContent=stage.name
    el('pit-score').textContent=count+' / '+stage.checks.length+' verified'+(first?' · '+first+' blocked':busy?' · '+busy+' active':'')
    el('pit-link').href='#tests?stage='+stage.id
    for(const [n,a] of [...el('stops').children].entries())a.classList.toggle('selected',i===n)
    scene?.select(i)
  }
  function update(){
    controls.textContent=playing?'Pause motion':'Play motion'
    controls.setAttribute('aria-pressed',String(playing))
    document.documentElement.classList.toggle('paused',!playing)
    scene?.play(active())
    if(loaded||!active()||!stages)return
    loaded=true
    const canvas=view.querySelector('canvas')
    const context=canvas.getContext('webgl2',{alpha:true,antialias:true,powerPreference:'low-power'})
    if(!context)return
    import('./circuit.js').then(({create})=>{
      scene=create(view,context,colors,[...el('stops').children],current)
      view.classList.add('rendered')
      canvas.addEventListener('webglcontextlost',()=>{scene.play(false);view.classList.remove('rendered')})
      scene.play(active())
    }).catch(()=>{view.classList.remove('rendered')})
  }
  controls.onclick=()=>{playing=!playing;try{localStorage.setItem('legacy-motion',playing?'on':'off')}catch{}update()}
  reduced.addEventListener('change',()=>{playing=!reduced.matches;update()})
  new IntersectionObserver(([e])=>{onScreen=e.isIntersecting;update()}).observe(view)
  document.addEventListener('visibilitychange',update)
  update()
  return s=>{
    if(!stages){
      current=Math.max(0,s.findIndex(v=>v.checks.some(c=>c.state==='blocked')))
      s.forEach((stage,i)=>{
        const a=document.createElement('a')
        a.href='#tests?stage='+stage.id
        a.style.setProperty('--cp',colors[i])
        a.setAttribute('aria-label','Checkpoint '+(i+1)+' · '+stage.name)
        a.innerHTML='<b>'+String(i+1).padStart(2,'0')+'</b>'+icon(stage.id)+'<span>'+stage.name+'</span>'
        a.onfocus=a.onpointerenter=()=>focus(i)
        el('stops').append(a)
      })
    }
    stages=s
    for(const [i,a] of [...el('stops').children].entries()){
      const n=s[i].checks.filter(c=>c.state==='pass').length
      a.style.setProperty('--complete',100*n/s[i].checks.length+'%')
      a.title=s[i].name+' · '+n+'/'+s[i].checks.length+' verified'
    }
    focus(current);update()
  }
}
