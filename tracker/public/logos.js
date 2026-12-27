import {requests} from './logo-requests.mjs'
const promptMap=new Map(requests.flatMap(([codes,text])=>codes.split(' ').map(code=>[code,text])))
const $=id=>document.getElementById(id)
const $$=s=>[...document.querySelectorAll(s)]
const icons={
 star:'<path d="m12 2 3.1 6.5 7.1 1-5.2 5 1.3 7L12 18l-6.3 3.5 1.2-7-5.1-5 7.1-1z"/>',
 up:'<path d="M6 10H3v11h3zm0 1c6-5 5-9 7-9 3 0 1 7 1 7h5a2 2 0 0 1 2 2.4l-1.4 7A3 3 0 0 1 17 21H6"/>',
 arrow:'<path d="M4 12h16m-7-7 7 7-7 7"/>',
 mix:'<path d="M3 6h2c6 0 8 12 14 12h2m-3-3 3 3-3 3M3 18h2c2 0 3-1 5-3m4-6c2-2 3-3 5-3h2m-3-3 3 3-3 3"/>',
 search:'<circle cx="10" cy="10" r="7"/><path d="m15 15 6 6"/>',
 split:'<path d="M12 2v20M8 8l-5 4 5 4m8-8 5 4-5 4"/>',
 dual:'<rect x="2" y="5" width="8" height="14" rx="1"/><rect x="14" y="5" width="8" height="14" rx="1"/>',
 palette:'<circle cx="12" cy="12" r="9"/><path fill="currentColor" d="M12 3a9 9 0 0 0 0 18z"/>',
 link:'<path d="m10 13 4-4m-5 0-3 3a4.3 4.3 0 0 0 6 6l3-3M9 8l3-3a4.3 4.3 0 0 1 6 6l-3 3"/>',
 x:'<path d="m6 6 12 12M6 18 18 6"/>',
 zoom:'<path d="M3 9V3h6m6 0h6v6m0 6v6h-6m-6 0H3v-6"/>',
 play:'<path d="m6 3 14 9-14 9z"/>',pause:'<path d="M8 4v16m8-16v16" stroke-width="4"/>'
}
icons.down='<g transform="rotate(180 12 12)">'+icons.up+'</g>'
icons.back='<g transform="rotate(180 12 12)">'+icons.arrow+'</g>'
const icon=k=>'<i aria-hidden="true"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round" stroke-linecap="round">'+icons[k]+'</svg></i>'
for(const i of $$('[data-i]'))i.outerHTML=icon(i.dataset.i)
const esc=str=>String(str).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;')
const hostKey=location.hash.match(/^#host=([0-9a-f]{64})$/)?.[1]
if(location.hash.startsWith('#host='))history.replaceState(null,'',location.pathname+location.search)
const modal=$('detail'),artwork=$('dialogArt'),panel=$('dialogInfo')
const pauses=matchMedia('(prefers-reduced-motion: reduce)')
let paused=pauses.matches
try{paused=paused||localStorage.getItem('legacy-motion')==='off'}catch{}
function motion(){document.body.classList.toggle('paused',paused);$('motion').innerHTML=icon(paused?'play':'pause');$('motion').setAttribute('aria-label',paused?'Play animation':'Pause animation')}
motion()
$('motion').onclick=()=>{paused=!paused;motion();try{localStorage.setItem('legacy-motion',paused?'off':'on')}catch{}}
const empty={up:0,down:0,featured:false,saved:false,mine:0}
let art=[],byId={},picks=['U13','U12'],votes={},owner=false,ready=false,tab='All',limit=24,active=''
let sliding=false,canvas=0,clock,busy=false,timeout
const stats=id=>votes[id]||empty
const saved=()=>art.filter(x=>stats(x.id).saved)
const preferred=['U15','U14','L01','L02','U13','U12','14D-U','14D-L','B11-U','B11-L','U16','U18','18C-U','18C-L','23D-U','23D-L','24A-U','24A-L']
const rank=id=>preferred.includes(id)?preferred.indexOf(id):100
function artHTML(x,hi=false){
 const src='/logo-art/'+x.code+(hi?'.png':'.webp')
 return '<span class="art" style="--ratio:'+x.ratio+';--offset:'+(-x.y*100/x.height)+'%;--height:'+(100/x.height)+'%;--width:calc('+x.ratio+' * var(--maxH))"><img '+(hi?'fetchpriority="high"':'loading="lazy"')+' decoding="async" alt="'+esc(x.brand+' • '+x.label)+'" src="'+src+'"></span>'
}
function mark(id){return '<span class="tag" data-mark="'+id+'" '+(stats(id).featured?'':'hidden')+'>'+icon('star')+'Hero pick</span>'}
function votesHTML(id){
 const s=stats(id)
 return '<div class="ballot" data-voter="'+id+'">'+['up','down','star'].map((k,i)=>{
 const a=['Upvote','Downvote',owner?'Feature as Hero’s pick':'Favorite'][i]
 const pressed=i===2?s.saved:s.mine===(i===0?1:-1)
 return '<button class="'+k+'" data-choice="'+k+'" title="'+a+'" aria-label="'+a+' '+id+'" aria-pressed="'+pressed+'" '+(!ready?'disabled':'')+'>'+icon(k)+(i<2?'<span>'+s[k]+'</span>':'')+'</button>'
 }).join('')+'</div>'
}
function label(x){return '<div><span class="id">'+x.brand+' / '+x.id+'</span><h3>'+esc(x.label)+'</h3></div>'}
function card(x,side=-1){
 const large=side!==-1,b=side===1||!large&&picks[1]===x.id,id=x.id,idx=picks.indexOf(id),hero=stats(id).featured
 const slot=large?side:idx
 return '<article data-id="'+id+'" class="card '+(b?'bside ':'')+(hero?'hero ':'')+(idx>=0&&!large?'current':'')+'"><div class="visual">'+
 (slot>=0?'<span class="slot">'+(slot?'B':'A')+'</span>':'')+mark(id)+'<button class="zoom" aria-label="Inspect '+id+'" data-open="'+id+'">'+artHTML(x,large)+icon('zoom')+'</button></div>'+
 '<div class="info">'+label(x)+votesHTML(id)+'</div>'+
 (large?'<div class="brief"><div><b>Hero’s prompt · edited</b><p>'+esc(promptMap.get(x.code)||x.brief)+'</p></div><button data-open="'+id+'">Full prompt ↗</button></div>':slots(id))+'</article>'
}
function slots(id){
 return '<div class="pick">'+['A','B'].map((v,i)=>'<button class="'+v.toLowerCase()+'" aria-label="Set '+id+' as '+v+'" aria-pressed="'+(picks[i]===id)+'" data-pick="'+id+'" data-side="'+i+'"><span>Compare </span>'+v+'</button>').join('')+'</div>'
}
function show(id){
 const x=byId[id];if(!x)return
 active=id
 $('detailName').textContent=x.label+' · '+x.brand+' / '+id
 artwork.innerHTML='<div class="paint">'+artHTML(x,true)+mark(id)+'</div>'
 panel.innerHTML='<div class="row">'+votesHTML(id)+slots(id)+'<a class="btn" href="/logo-art/'+x.code+'.png" target="_blank" rel="noopener">'+(x.pair?'Original pair':'Original PNG')+' ↗</a></div>'+
 '<strong>Hero’s prompt · edited for clarity</strong><p>'+esc(promptMap.get(x.code)||x.brief)+'</p><strong>Design direction</strong><p>'+esc(x.brief)+'</p><details open><summary>Full generation prompt</summary><p>'+esc(x.prompt)+'</p></details>'
 modal.showModal();modal.scrollTop=0
}
$('close').onclick=()=>modal.close()
$('closeShare').onclick=()=>$('sharing').close()
for(const d of [modal,$('sharing')])d.addEventListener('click',e=>{if(e.target===d&&(e.clientX<d.getBoundingClientRect().left||e.clientX>d.getBoundingClientRect().right||e.clientY<d.getBoundingClientRect().top||e.clientY>d.getBoundingClientRect().bottom))d.close()})
modal.onclose=()=>{active='';artwork.replaceChildren();panel.replaceChildren()}
function url(){return location.origin+'/logos?pair='+picks.join(',')+(sliding?'&view=slider':'')}
$('share').onclick=()=>{$('pairlink').value=url();$('sharing').showModal();$('pairlink').select()}
function updatePair(scroll=false){
 $('boards').innerHTML=picks.map((id,i)=>card(byId[id],i)).join('')
 $('match').classList.toggle('sliding',sliding);$('slider').hidden=!sliding
 $('duel').setAttribute('aria-pressed',!sliding);$('wipe').setAttribute('aria-pressed',sliding)
 $('slider').innerHTML=sliding?picks.map((id,i)=>'<div class="paint '+(i?'right bside':'')+'"><div class="slot">'+(i?'B':'A')+'</div>'+artHTML(byId[id],true)+'</div>').join('')+'<div class="handle"></div><input type="range" min="0" max="100" value="50" aria-label="Reveal design A over design B">':''
 if(sliding){const input=$('slider').querySelector('input');input.oninput=()=>$('slider').style.setProperty('--split',input.value+'%');input.oninput()}
 history.replaceState(null,'',url())
 if(scroll)window.scrollTo({top:0,behavior:paused?'instant':'smooth'})
}
function pair(ids,scroll=true){
 if(ids.length!==2||!ids.every(id=>Object.hasOwn(byId,id))||ids[0]===ids[1])return
 picks=[...ids];updatePair(scroll);renderGrid()
}
const tabs=['All','Unlocked','Legacy','Hero picks','Favorites','Unvoted']
function filter(){
 const query=$('find').value.trim().toLowerCase(),g=$('series').value
 let list=art.filter(x=>(tab==='All'||x.brand===tab||tab==='Unvoted'&&!stats(x.id).mine||tab==='Hero picks'&&stats(x.id).featured||tab==='Favorites'&&stats(x.id).saved)&&(!g||g===x.group)&&(!query||[x.label,x.group,x.brief,x.id,promptMap.get(x.code),x.prompt].join(' ').toLowerCase().includes(query)))
 const score=x=>{const s=stats(x.id);return {net:s.up-s.down,total:s.up+s.down,unseen:!s.mine?1:0,picks:-rank(x.id)}[$('order').value]||0}
 return list.sort((a,b)=>score(b)-score(a)||($('order').value==='code'?a.id.localeCompare(b.id):rank(a.id)-rank(b.id)))
}
function renderGrid(reset=false){
 if(reset){limit=24}
 const list=filter()
 $('count').textContent=list.length+' / '+art.length
 $('tabs').innerHTML=tabs.map(t=>'<button data-tab="'+t+'" aria-pressed="'+(t===tab)+'">'+t+'</button>').join('')
 $('grid').innerHTML=list.slice(0,limit).map(x=>card(x)).join('')||'<p class="empty">'+(tab==='Favorites'?'Tap the star on a logo to save it here.':'No designs match these filters.')+' <button data-clear="1">Show all designs</button></p>'
 $('more').hidden=list.length<=limit
 $('more').textContent='Load '+Math.min(24,list.length-limit)+' more'
}
function clear(t){$('find').value='';$('series').value='';tab=t;renderGrid(true)}
function advance(shuffle){
 const pool=filter().map(x=>x.id)
 let ids=pool.filter(id=>!picks.includes(id))
 if(ids.length<2)ids=pool
 if(ids.length<2)return say('Choose a filter with at least two designs.')
 if(shuffle){const a=ids.splice(Math.floor(Math.random()*ids.length),1)[0];return pair([a,ids[Math.floor(Math.random()*ids.length)]])}
 const index=Math.max(0,pool.indexOf(picks[1])+1)
 const order=pool.slice(index).concat(pool.slice(0,index))
 const next=order.filter(id=>!picks.includes(id))
 pair((next.length>1?next:order).slice(0,2))
}
function say(s){clearTimeout(timeout);$('toast').textContent=s;$('toast').hidden=false;timeout=setTimeout(()=>$('toast').hidden=true,2400)}
function message(s){$('notice').hidden=!s;$('notice').textContent=s}
function status(){
 $('savedN').textContent=saved().length
 $('voter').textContent=owner?'Hero mode · Stars are highlighted publicly as Hero picks.':'One vote per design per browser. Your stars are private to this browser.'
 for(const b of $$('[data-voter]')){
  const s=stats(b.dataset.voter)
  for(const btn of b.children){
   const k=btn.dataset.choice
   btn.disabled=!ready
   if(k!=='star')btn.querySelector('span').textContent=s[k]
   const val=k==='star'?s.saved:s.mine===(k==='up'?1:-1)
   if(btn.getAttribute('aria-pressed')!==String(val))btn.setAttribute('aria-pressed',val)
  }
 }
 for(const m of $$('[data-mark]')){m.hidden=!stats(m.dataset.mark).featured;m.closest('.card')?.classList.toggle('hero',!m.hidden)}
}
let sequence=0
async function sync(action=null){
 if(busy)return
 const ticket=++sequence
 busy=!!action
 try{
  const r=await fetch('/api/logos',{method:action?'POST':'GET',headers:action?{'Content-Type':'application/json','X-Logo-Picker':'1'}:{},body:action?JSON.stringify(action):undefined,cache:'no-store',credentials:'same-origin',signal:AbortSignal.timeout(10000)})
  if(!r.ok)throw Error(String(r.status))
  const data=await r.json()
  if(ticket!==sequence)return
  ready=true;votes=data.votes;owner=data.owner
  $('live').className='online';$('live').textContent='Live voting'
  message('');status()
  if(action?.id){
   if(['Favorites','Unvoted','Hero picks'].includes(tab)||['net','total','unseen'].includes($('order').value))renderGrid()
   if(Object.hasOwn(action,'star'))say(action.star?(owner?'Added to Hero picks':'Saved to favorites'):'Removed from favorites')
  }else if(!action&&(['Hero picks','Favorites'].includes(tab)||['net','total'].includes($('order').value))&&!$('grid').contains(document.activeElement))renderGrid()
 }catch{
  if(ticket!==sequence)return
  $('live').textContent='Reconnecting';$('live').className=''
  message(action?.host?'The private shortcut did not connect. Open it again to edit Hero picks.':action?'Could not confirm this change. Check your vote and try again.':'Votes are temporarily offline. You can still compare designs.')
 }finally{if(ticket===sequence)busy=false}
}
function engage(btn){
 if(busy)return say('Saving the previous choice…')
 const id=btn.closest('[data-voter]').dataset.voter,k=btn.dataset.choice,s=stats(id)
 const sign=k==='up'?1:-1
 const change=k==='star'?{id,star:!s.saved}:{id,vote:s.mine===sign?0:sign}
 if(!paused&&(!change.vote&&change.star||change.vote))burst(btn,k)
 sync(change)
}
function burst(el,k){
 for(let i=0;i<9;i++){
  let p=document.createElement('span')
  p.className='spark';p.style.background=k==='star'?'#ffda68':k==='down'?'#ff707f':'#56ffda'
  el.append(p)
  const a=i*Math.PI*2/9,tx=Math.cos(a)*38,ty=Math.sin(a)*30
  p.animate([{transform:'scale(0.3)'},{transform:'translate('+tx+'px,'+ty+'px) rotate(74deg)',opacity:1,offset:.6},{transform:'translate('+tx*1.25+'px,'+(ty*1.25+10)+'px) rotate(140deg)',opacity:0}],{duration:460,easing:'ease-out'}).finished.then(()=>p.remove(),()=>p.remove())
 }
}
document.addEventListener('click',e=>{
 const btn=e.target.closest('button')
 if(!btn)return
 const d=btn.dataset
 if(d.open)show(d.open)
 else if(d.tab){tab=d.tab;renderGrid(true)}
 else if(d.clear)clear('All')
 else if(d.choice)engage(btn)
 else if(d.pick){const ids=[...picks],i=Number(d.side);if(ids[1-i]===d.pick)ids.reverse();else ids[i]=d.pick;if(modal.open)modal.close();pair(ids)}
})
async function start(){
 try{
  const req=await fetch('/logo-art/catalog.json')
  if(!req.ok)throw Error('catalog')
  art=await req.json()
  byId=Object.fromEntries(art.map(x=>[x.id,x]))
  const params=new URLSearchParams(location.search),ids=(params.get('pair')||'').split(',')
  if(ids.length===2&&ids[0]!==ids[1]&&ids.every(id=>Object.hasOwn(byId,id)))picks=ids
  sliding=params.get('view')==='slider'
  for(const g of new Set(art.map(x=>x.group)))$('series').add(new Option(g,g))
  $('mix').onclick=()=>advance(true);$('next').onclick=()=>advance(false)
  $('wipe').onclick=()=>{sliding=true;updatePair()};$('duel').onclick=()=>{sliding=false;updatePair()}
  $('originals').onclick=()=>{let top=art.filter(x=>stats(x.id).featured).map(x=>x.id);pair(top.length>1?top.slice(0,2):['U13','U12']);clear('Hero picks')}
  $('remix').onclick=()=>{pair(['U15','U14']);clear('All')}
  $('paper').onclick=()=>{canvas=(canvas+1)%3;document.body.classList.toggle('white',canvas===1);document.body.classList.toggle('ink',canvas===2)}
  $('more').onclick=()=>{limit+=24;renderGrid()}
  $('find').oninput=() =>renderGrid(true)
  $('series').onchange=$('order').onchange=()=>renderGrid(true)
  $('showSaved').onclick=()=>{clear('Favorites');$('collection').scrollIntoView({behavior:paused?'instant':'smooth'})}
  updatePair();renderGrid()
  await sync(hostKey?{host:hostKey}:null)
  if(hostKey&&owner) {updatePair();renderGrid()}
  const refresh=()=>{clearInterval(clock);if(!document.hidden)clock=setInterval(()=>{if(!busy)sync()},30000)}
  refresh()
  document.addEventListener('visibilitychange',()=>{refresh();if(!document.hidden&&!busy)sync()})
 }catch{message('The artwork could not load. Refresh the gallery to retry.')}
}
start()
