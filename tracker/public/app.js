import {activityHours,activityTimeline,pullActivity,workSummary,contributor} from './pulls.mjs'
import {describeBuild} from './build-status.mjs'
import {startRefresh,feedState,checkScoreModel} from './refresh.mjs'
import {teamScore,teamBreakdown,checkShare,remainingPoints} from './team-score.mjs'
import {queues,leadFor} from './queues.mjs'
import {finishPlan,titles,workFilter,batches,sharedRuns} from './finish.mjs'
import {renderFinish} from './finish.js'
import {evidenceLink,milestones,score,labels,kinds,fingerprint,git,reviewed4Glory} from './rules.mjs'
import {gallery} from './gallery.js'
import {circuit} from './arena.js'
import {defense} from './defense.js'
import {blockers} from './blockers.js'
import icons from './icons.js'
const $=s=>document.querySelector(s)
const $$=s=>Array.from(document.querySelectorAll(s))
const escape=s=>String(s).replace(/[&<>"']/g,c=>'&#'+c.charCodeAt(0)+';')
const icon=n=>'<svg aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">'+icons[n]+'</svg>'
const date=(s,short=false)=>new Date(s).toLocaleString('en-US',{month:'short',day:'numeric',hour:'numeric',minute:'2-digit',...short?{}:{year:'numeric',timeZoneName:'short'}})
const tag=(state,name=labels[state])=>'<span class="tag '+state+'"><i class="dot"></i>'+escape(name)+'</span>'
const tint=['#4bf0c8','#66c9ff','#ffa67f','#c49aff','#54e3ef','#ffd477','#fe8998','#73adff','#57ecc5','#ffcc63']
const pages=['overview','tests','activity','defense']
const refreshCircuit=circuit(tint,icon)
let board, course, digest, commits=[], pulls=[], latest, rows=[], feed='all', signals={}, relay=false, access=false, branchOnline=false
const scoped='legacy-readonly'
const start=location.hash.slice(1)
if(/^view=[0-9a-f]{64}$/.test(start)){
  sessionStorage.setItem(scoped,start.slice(5))
  history.replaceState(null,'',location.pathname+'#overview')
}
const filters={stage:$('#stage'),status:$('#status'),q:$('#query')}
const popup=$('#details')
const find=id=>board.checks.find(c=>c.id===id)
const shareURL=(id,vars)=>'#'+id+(vars&&vars.size?'?'+vars:'')
const link=(path,text)=>'<a class="action" href="'+git+'/'+path+'" target="_blank" rel="noopener">'+escape(text)+' '+icon('external')+'</a>'

// Only compare completed live refreshes. Painting the cached report first,
// reopening the team dialog or switching views should never trigger a gain.
let previousEstimate
let hourly=activityHours([],[],Date.now()), previousActivity=new Map()
function scoreChange(){
  const current=Number($('#meter').getAttribute('aria-valuenow'))
  const gain=current-previousEstimate
  previousEstimate=current
  if(!(gain>0)||document.hidden||document.documentElement.classList.contains('paused')||
     matchMedia('(prefers-reduced-motion: reduce)').matches)return
  const hero=$('#hero')
  if(!hero.getClientRects().length)return
  $('#runner').dataset.gain='+'+gain.toFixed(1)
  hero.classList.add('gained')
}
for(const event of ['animationend','animationcancel'])$('#major').addEventListener(event,e=>{
  if(e.animationName==='score-rise')$('#hero').classList.remove('gained')
})
let glory=null
function comparison(){
  const interop=find('live-crossplay')
  const tested=interop.state==='pass'?interop.evidence.metrics.crossplay.version:null
  const availability=glory?'Latest '+glory.latest+' · Online minimum '+glory.minimum+(glory.alpha?' · Invite only':''):'Release feed unavailable · Last reviewed '+reviewed4Glory
  const verdict=glory&&glory.latest!==(tested||reviewed4Glory)?'New build needs review':
    tested&&glory?'Verified on '+tested:'Crossplay unverified'
  const status=$('#glory-status')
  if(status)status.textContent=availability+'. '+verdict+'. Test a real rollback match with both native and Cemu-Poyo clients. Our local tests and PC speed comparison cannot establish this.'
  const review=find('candidate-review')
  const proof=review.state==='pass'?review.evidence.metrics.shootout:null
  const controls=new Map([
    ['smash4pc',['Smash4PC','Startup tested','v0.1.2 · Partial data, no renderer. Two 10-second intervals recorded 42.2 and 58.6 swaps per second.']],
    ['cemu',['Cemu','Runtime located','2.6 · The US update matches. The original base files are incomplete.']],
    ['4glory-poyo',['4Glory · Cemu-Poyo',verdict,availability+'. Verify the running backend separately from the installer.']],
    ['4glory-4xm',['4Glory + 4xM','Mod identified','1.8.2 · Compare against Legacy as a separate workload. Different rules affect performance.']]
  ])
  for(const row of proof?.results||[])if(!controls.has(row.control))controls.set(row.control,[row.control])
  $('#bench-title').textContent=proof?'Candidate comparison passed':'Waiting for matched games'
  $('#bench-count').textContent=(proof?controls.size:0)+' / '+controls.size+' comparisons verified'
  $('#bench-list').innerHTML=[...controls].map(([key,[name,state,note]])=>{
    const results=proof?.results.filter(x=>x.control===key)
    if(results){
      state=results[0].same_rules?'Matched rules':'Different rules'
      note=results.map(x=>x.cache+' · '+x.p95_work_reduction.toFixed(1)+'% lower p95 tick time').join(' / ')
    }
    return '<article class="'+(results?'measured':'')+'"><em>'+escape(state)+'</em><b>'+escape(name)+'</b><small>'+escape(note)+'</small></article>'
  }).join('')
  $('#bench-note').textContent=proof?'Reviewed at '+review.evidence.revision.slice(0,7):'Hero’s partial build completed two 1,200-frame startup runs with matching final trace rows. Startup timings cannot establish a match winner.'
}
function testUpdates(){
  const panel=$('#proof-ledger'), list=$('#proof-items')
  const events=activityTimeline((latest.events||[]).filter(e=>find(e.id)&&e.name&&Number.isFinite(Date.parse(e.at)))).slice(0,3)
  panel.hidden=!events.length
  const key=JSON.stringify(events)
  if(list.dataset.snapshot===key)return
  const fresh=!!list.dataset.snapshot
  list.dataset.snapshot=key
  list.replaceChildren(...events.map(e=>{
    const link=document.createElement('a'), label=document.createElement('span'), stamp=document.createElement('time')
    link.href='#tests?check='+encodeURIComponent(e.id)
    link.title=e.note||e.name
    label.textContent=e.name
    stamp.dateTime=e.at
    stamp.textContent=new Date(e.at).toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'})
    stamp.title=new Date(e.at).toLocaleString()
    link.append(label,stamp)
    return link
  }))
  if(fresh&&events.length&&!document.hidden&&!document.documentElement.classList.contains('paused')&&!matchMedia('(prefers-reduced-motion: reduce)').matches)
    list.firstChild.animate([{background:'#39ffd540',transform:'translateX(-6px)'},{background:'transparent',transform:'none'}],{duration:1100})
}
function pointPanel(name,detail,open){
  const line=(label,value)=>'<div><div>'+label+'</div><output>'+value+'</output></div>'
  const {groups,base,activity,adjustment,raw}=detail
  return '<details class="point-panel" data-owner="'+name+'"'+(open?' open':'')+'>'+
    '<summary aria-label="'+name+' point breakdown, '+raw.toFixed(3)+' points">Point breakdown'+
    '<span class="point-precise">'+raw.toFixed(3)+'</span>'+icon('right')+'</summary>'+
    '<div class="point-list">'+groups.map(g=>line(escape(g.label)+'<small>'+g.passed+' / '+g.count+
      ' passed</small>',g.raw.toFixed(3)+' / '+g.cap)).join('')+
    (adjustment>0?line('Handoff adjustment','+'+adjustment.toFixed(3)):'')+
    '</div><div class="point-total">'+line('Retained',base.toFixed(3))+
    line('Activity','+'+activity.toFixed(3))+line('Total',raw.toFixed(3))+'</div>'+
    '<small>Points follow the workstream. Activity can expire. The card rounds down to tenths.</small></details>'
}
let runs=[]
function overview(){
  comparison()
  testUpdates()
  const {totals:t,checks}=board
  const {current:{people,percent,assignments},retained,details}=teamBreakdown(board,signals,latest.seimyOriginalPercent)
  const plan=finishPlan(checks,assignments)
  renderFinish($('#finish'),plan,checks,escape,icon,remainingPoints(board,signals,latest.seimyOriginalPercent),sharedRuns(runs,checks))
  const dispatch=$('#dispatch')
  const lanes=queues(board.checks,assignments)
  const html=Object.entries(lanes).map(([lead,lane])=>{
    const description=lead==='Hero'?'Gameplay, online, devices & integration':'Build, graphics, menus & modes'
    const counts=lane.groups.map(g=>g.name+' '+g.count).join(' · ')
    return '<a data-lead="'+lead+'" href="#tests?lead='+lead+'">'+
      '<b>'+lead+'</b><span>'+description+'</span><strong>'+lane.ids.size+' <small>left</small></strong>'+
      '<small>'+(lead==='Hero'?lane.active+' active · '+lane.blocked+' blocked':counts)+'</small>'+icon('arrow')+'</a>'
  }).join('')
  if(dispatch.dataset.last!==html){
    const selected=dispatch.contains(document.activeElement)&&document.activeElement.dataset.lead
    dispatch.innerHTML=html
    dispatch.dataset.last=html
    if(selected)dispatch.querySelector('[data-lead="'+selected+'"]')?.focus({preventScroll:true})
  }
  dispatch.hidden=false
  const pulse=$('#team-pulse')
  if(pulse && prsAvailable){
    const grid=pulse.querySelector('.pulse-grid')
    const cards=teamWork.map(({name,recent,commit},i)=>{
      const p=recent[0]
      const state=p?(p.merged?'Merged':p.draft?'Draft':'Open')+' #'+p.id:commit?'Commit '+commit.sha.slice(0,7):'No linked PR'
      const events=hourly.get(name).reduce((n,v)=>n+v,0)
      return '<a href="#crew" style="--accent:'+['#55edda','#ffab73','#86bdff','#d4a4ff'][i]+'"><b>'+name+' <strong>'+people[i].points.toFixed(1)+' / '+people[i].cap+'</strong></b><span>'+escape(state)+'</span><small>'+events+' GitHub event'+(events===1?'':'s')+' · 24h</small></a>'
    }).join('')
    if(grid.dataset.last!==cards){
      grid.innerHTML=cards
      grid.dataset.last=cards
    }
    pulse.querySelector('div>span').textContent=lastReceipt
    pulse.hidden=false
  }
  const expanded=new Set($$('#crew .point-panel[open]').map(el=>el.dataset.owner))
  const focusOwner=document.activeElement?.closest('#crew .point-panel')?.dataset.owner
  $('#crew').innerHTML=people.map(({name,points,cap,detail},i)=>
    '<div style="--ink:'+['#55edda','#ffab73','#86bdff','#d4a4ff'][i]+'"><b>'+(name==='T26'?'T26 · Modes':name)+'</b><strong>'+points.toFixed(1)+' <small>/ '+cap+' pts</small></strong><span>'+detail+'</span><i style="--fill:'+details[name].raw*100/cap+'%"></i></div>').join('')
  const coverage=[
    'Seven-frame timing · host integration',
    'Vulkan rematch · target over 120 distinct FPS',
    'Menus, costumes and accessibility',
    'Stages, modes, replays and compatibility'
  ]
  for(const [i,el] of $$('#crew>div').entries()){
    const work=teamWork[i], local=rows.find(r=>r.who===i)
    el.dataset.player='P'+(i+1)
    const recent=work.recent.map(p=>{
      const state=p.merged?'Merged':p.draft?'Draft':'Open'
      const hint=state+' #'+p.id+' · '+escape(p.title)+' · '+date(p.mergedAt||p.date,true)
      return '<a class="pr-token" data-state="'+state+'" title="'+hint+'" aria-label="'+hint+'" target="_blank" rel="noopener" href="'+git+'/pull/'+p.id+'">'+(p.merged?'✓ ':state+' ')+'#'+p.id+'</a>'
    }).join('')
    const history=hourly.get(work.name), volume=history.reduce((n,v)=>n+v,0)
    const peak=Math.max(1,...history)
    const old=previousActivity.get(work.name)
    if(old!=null&&volume>old)el.classList.add('fresh-work')
    if(prsAvailable)previousActivity.set(work.name,volume)
    el.insertAdjacentHTML('beforeend','<div class="work-hours" title="Public commits, PR arrivals and merges by hour" aria-hidden="true">'+
      history.map(n=>'<u style="height:'+(n?Math.max(18,100*n/peak):9)+'%;opacity:'+(n?1:.23)+'"></u>').join('')+
      '</div><span class="event-count">'+(prsAvailable?volume+' GitHub event'+(volume===1?'':'s')+' · past 24h':'Checking activity')+'</span>')
    const newest=work.commit&&(!work.latest||Date.parse(work.commit.at)>Date.parse(work.latest.date))
    const action=newest?link('commit/'+work.commit.sha,work.commit.title.slice(0,62)):
      work.latest?'<a rel="noopener" target="_blank" href="'+git+'/pull/'+work.latest.id+'">#'+work.latest.id+' '+escape(work.latest.title)+' ↗</a>':''
    const checks=assignments[work.name].map(find)
    const count=state=>checks.filter(c=>c.state===state).length
    const next=['build','verify','approval','blocked'].flatMap(k=>plan.bins[k]).map(find).find(c=>assignments[work.name].includes(c.id))
    const tally=count('pass')+' / '+checks.length+' passed · '+count('active')+' active'+(count('blocked')?' · '+count('blocked')+' blocked':'')
    const scope='#tests?owner='+work.name, lead=leadFor(work.name)
    const base=retained.people[i].points, live=people[i].points-base
    el.insertAdjacentHTML('beforeend','<a class="crew-checks" href="'+scope+'" aria-label="'+work.name+' checks, '+tally+'">'+tally+icon('arrow')+'</a>'+
      pointPanel(work.name,details[work.name],expanded.has(work.name))+
      (live>0?'<span class="point-split">'+base.toFixed(1)+' retained · +'+live.toFixed(1)+' from activity</span>':'')+
      '<div class="assignment"><em>'+(next?lead+' covers':'Complete')+'</em> '+link('blob/main/docs/agents/'+lead.toUpperCase()+'.md',coverage[i])+'</div>'+
      (next?'<div class="assignment"><em>Next</em> <a href="'+scope+'&amp;check='+next.id+'">'+escape(next.name)+'</a></div>':'')+'<span>'+(prsAvailable?work.text:'Checking PR feed')+'</span>'+action+
      (recent?'<div class="receipts">'+recent+'</div>':'')+
      (local?'<span>Relay · '+date(local.at,true)+'</span>':''))
    if(work.name===focusOwner)el.querySelector('.point-panel summary').focus({preventScroll:true})
  }
  $('#hero').style.setProperty('--point',percent+'%')
  $('#major').textContent=Math.floor(percent)
  $('#minor').textContent=percent===100?'':percent.toFixed(1).slice(-2)
  $('#meter').setAttribute('aria-valuenow',percent)
  $('#meter').setAttribute('aria-label','Project progress estimate')
  $('#meter').setAttribute('aria-valuetext',percent+' percent estimated, '+t.pass+' of '+checks.length+' checks verified')
  $('#score').innerHTML='<strong>'+board.percent.toFixed(1)+'% verified</strong> · '+t.pass+' of '+checks.length+' checks'
  $('#basis').textContent=percent>retained.percent?retained.percent.toFixed(1)+' retained + '+(percent-retained.percent).toFixed(1)+' activity points ↗':'Score breakdown · See what remains ↗'
  $('#age').textContent='Test report · '+date(board.updated,true)
  const states=Object.keys(labels).filter(k=>k!=='failed'||t.failed)
  $('#summary').style.setProperty('--states',states.length)
  $('#summary').innerHTML=states.map(k=>`<a class="summary ${k}" href="#tests?status=${k}">${icon(k)}<strong>${t[k]}</strong><span>${labels[k]}</span></a>`).join('')
  $('#sources').innerHTML='<span>'+icon('github')+(branchOnline?commits.length+' public commits':commits.length?commits.length+' commits · partial feed':'GitHub unavailable')+'</span><span>'+icon('online')+(relay?'Relay connected':'Relay unavailable')+'</span><button class="action" id="team">'+(access?'Team details':'Private activity')+' '+icon('right')+'</button>'
  $('#team').onclick=team
  refreshCircuit(board.stages)
  $('#map').innerHTML=board.stages.map((s,i)=>{
    const n=s.checks.length, done=s.checks.filter(c=>c.state==='pass').length, p=Math.floor(done*100/n)
    return `<a href="#tests?stage=${s.id}" class="lap" style="--tint:${tint[i]}"><div class="lap-top">${icon(s.id)}<span>CP ${String(i+1).padStart(2,'0')}</span></div><h3>${escape(s.name)}</h3><div class="track"><div style="width:${p}%"></div></div><div class="tally"><span>${done} / ${n} verified</span><b>${p}%</b></div></a>`
  }).join('')
  const panel=(name,symbol,txt,ids,names)=>`<article class="mini"><h3>${icon(symbol)} ${name}</h3><p>${txt}</p><div>${ids.map((id,i)=>'<a href="#tests?check='+id+'">'+tag(find(id).state,names[i])+'</a>').join('')}</div></article>`
  $('#lab').innerHTML=panel('Simulated peers','network','Two players under delay, packet loss and reordering.',['simulated-delay','simulated-loss','native-loopback'],['Delay','Packet loss','Local UDP'])+
    panel('Rollback','run','Seven-frame rewinds, plus input changes between ticks.',['rewind-windows','rewind-match','live-subframe'],['Simulation','Match','Subframe'])+
    panel('Live multiplayer','ping','Independent clients, four one-way delays, zero desyncs.',['online-0ms','online-40ms','online-80ms','online-120ms'],['0 ms','40 ms','80 ms','120 ms'])
}
function tests(){
  const query=filters.q.value.toLowerCase().trim().split(/\s+/)
  const args=new URLSearchParams(location.hash.split('?')[1]), owner=args.get('owner'), lead=args.get('lead')
  const {assignments}=teamScore(board,signals,latest.seimyOriginalPercent)
  const lanes=queues(board.checks,assignments)
  const lane=Object.hasOwn(lanes,lead)?lanes[lead]:null
  const work=args.get('work'),batch=args.get('batch')
  const assigned=lane?lane.ids:Object.hasOwn(assignments,owner)?new Set(assignments[owner]):null
  const group=workFilter(finishPlan(board.checks,assignments),work,assigned,batch)
  const hits=board.checks.filter(c=>(!group||group.has(c.id))&&(!filters.stage.value||filters.stage.value===c.stage)&&(!filters.status.value||filters.status.value===c.state)&&query.every(q=>[c.id,c.name,c.test,c.group,kinds[c.kind]].join(' ').toLowerCase().includes(q)))
  $('#found').textContent=(lane?lead+' · Remaining · ':assigned?owner+' · ':'')+
    (Object.hasOwn(titles,work)?titles[work]+' · ':'')+(work==='build'&&Object.hasOwn(batches,batch)?batches[batch][0]+' · ':'')+hits.length+' of '+(group?.size??board.checks.length)+' checks'
  // Keep the course and its colors intact while showing the next dependency first.
  const stages=board.stages.map((s,i)=>({s,i}))
  if(Object.hasOwn(titles,work)){
    const order=new Map([...group].map((id,i)=>[id,i]))
    hits.sort((a,b)=>order.get(a.id)-order.get(b.id))
    const first=new Map()
    hits.forEach((c,i)=>{if(!first.has(c.stage))first.set(c.stage,i)})
    stages.sort((a,b)=>(first.get(a.s.id)??hits.length)-(first.get(b.s.id)??hits.length))
  }
  $('#rows').innerHTML=stages.map(({s,i})=>{
    const rows=hits.filter(c=>c.stage===s.id)
    if(!rows.length)return ''
    return `<section><div class="test-top" style="color:${tint[i]}">${icon(s.id)}<h3>${escape(s.name)}</h3><strong>${rows.filter(c=>c.state==='pass').length} / ${rows.length} verified</strong></div>${rows.map(c=>`<button class="check" data-id="${c.id}"><span><strong>${escape(c.name)}</strong><small>${escape(c.test)}</small></span><span class="kind">${kinds[c.kind]}</span>${tag(c.state)}${icon('arrow')}</button>`).join('')}</section>`
  }).join('')||'<p class="empty">No matching tests. Try another term or clear the filters.</p>'
}
const people=['Hero88go','Seimy','Peace','T26']
function activity(){
  const relayItems=rows.length?rows.map(r=>({at:new Date(r.at).toISOString(),hero:r.who===0,from:'relay',symbol:'online',name:people[r.who]+' · '+({activity:'Local activity',snapshot:'Machine snapshot',commit:'Local commit observed',change:'Working copy updated'})[r.type],
    note:[r.branch,...r.topics,r.changed!=null?r.changed+' changed files':'',r.outside!=null?r.outside+' outside main':'',r.ahead!=null?r.ahead+' ahead of upstream':''].filter(Boolean).join(' · ')})):relayFeed
  const items=activityTimeline(
    board.events.map(v=>({...v,hero:v.author==='Hero',from:'test',symbol:'badge',url:typeof v.source==='string'&&/^[a-f0-9]{40}$/.test(v.source)?git+'/commit/'+v.source:'#tests?check='+v.id})),
    pulls,
    commits.map(c=>({at:c.at,hero:contributor(c.author)==='Hero',from:'github',symbol:'commit',url:git+'/commit/'+c.sha,name:c.title,note:[contributor(c.author),c.branch,c.sha.slice(0,7)].filter(Boolean).join(' · ')})),
    relayItems
  )
  const top=items[0], strip=$('#live-strip')
  if(top){
    const line=top.from==='relay'?top.note:top.name
    const key=top.at+' '+line
    if(strip.dataset.event!==key){
      strip.hidden=false
      strip.querySelector('small').textContent={test:'Test log',github:'GitHub',relay:'Relay'}[top.from]
      strip.querySelector('span').textContent=line
      strip.querySelector('time').textContent=date(top.at,true)+' ↗'
      strip.querySelector('time').dateTime=top.at
      if(strip.dataset.event&&!document.documentElement.classList.contains('paused')&&!matchMedia('(prefers-reduced-motion: reduce)').matches)
        strip.animate([{background:'#186c68'},{background:'#0d213c'}],{duration:1250})
      strip.dataset.event=key
    }
  }
  const html=v=>{
    const el=v.url?'a':'div'
    return `<${el} class="entry" ${v.url?'href="'+v.url+'"':''} ${v.url?.startsWith(git+'/')?'target="_blank" rel="noopener"':''}><time>${date(v.at,true)}</time><span class="who ${v.from}">${icon(v.symbol)}</span><div><strong>${escape(v.name)}</strong><p>${escape(v.note)}</p></div>${v.url?icon(v.url.startsWith('#')?'arrow':'external'):''}</${el}>`
  }
  $('#latest').innerHTML=items.slice(0,5).map(html).join('')
  $('#relay-latest').innerHTML=relayItems.slice(0,2).map(html).join('')
  $('#history').innerHTML=items.filter(v=>feed==='all'||v.from===feed||(feed==='hero'&&v.hero)).map(html).join('')||'<p class="empty">'+(feed==='hero'?'No Hero activity in this snapshot.':feed==='relay'&&!access?'<button class="action" id="teamOpen">Connect a private Relay view ↗</button>':'No activity in this feed yet.')+'</p>'
  if($('#teamOpen'))$('#teamOpen').onclick=team
}
function team(){
  modal('<div class="cap">'+icon('online')+' Relay</div><h2 id="detail-title">Team activity</h2>'+
    (access?people.map((who,i)=>{
      const r=rows.find(r=>r.who===i)
      return '<h3>'+who+'</h3><p>'+(r?date(r.at)+' · '+escape(r.topics.join(', ')||'Snapshot received'):'No new snapshot in the past 24 hours.')+'</p>'
    }).join('')+'<button class="action" id="teamevents">Open the private timeline →</button><button class="action" id="remove">Disconnect this tab</button>':
    '<p>The estimate includes project signals from all four team members when available. The team timeline shows private branch names, commit times and work categories for 24 hours.</p><p>Open your private Legacy shortcut, or use your Relay link here. This tab derives a read-only code locally. Your original Relay key stays in your browser.</p><form id="connect"><input type="password" autocomplete="off" aria-label="Private team link" placeholder="Private Relay or Legacy link" required><button>Connect this tab</button><p role="status"></p></form>'))
  if(access){
    $('#remove').onclick=()=>{sessionStorage.removeItem(scoped);rows=[];access=false;overview();activity();close()}
    $('#teamevents').onclick=()=>{close();location.hash='activity';$('#feeds [data-view="relay"]').click()}
  }else $('#connect').onsubmit=async e=>{
    e.preventDefault()
    const form=e.target, v=form.querySelector('input').value.trim()
    form.querySelector('input').value=''
    const code=v.split('#').at(-1)
    const hash=async x=>Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',new TextEncoder().encode(x))),v=>v.toString(16).padStart(2,'0')).join('')
    let view=/^view=[0-9a-f]{64}$/.test(code)?code.slice(5):/^[0-9a-f]{64}$/.test(code)?await hash('smash4-legacy-view-v1:'+await hash(code)):''
    if(view && await loadRows(view)){
      sessionStorage.setItem(scoped,view)
      overview();activity();team()
    }else form.querySelector('p').textContent='Could not open that private view. Check your team link.'
  }
}
async function loadRows(view){
  rows=[];access=false
  if(!view)return false
  try {
    const res=await fetch('/api/team',{headers:{Authorization:'Bearer '+view},redirect:'error',cache:'no-store',signal:AbortSignal.timeout(9000)})
    if(!res.ok)return false
    const data=await res.json()
    rows=data.rows.filter(r=>r.at>Date.now()-86400000&&Number.isInteger(r.who)&&r.who>=0&&r.who<people.length)
    access=true
  } catch {}
  return access
}
function modal(html){
  $('#body').innerHTML=html
  if(!popup.open)popup.showModal()
  popup.scrollTop=0
}
function detail(c){
  const r=c.evidence
  const proof=evidenceLink(r)
  modal(`<div class="cap">${icon(c.stage)} ${escape(c.group)} · ${kinds[c.kind]}</div>
  <h2 id="detail-title">${escape(c.name)}</h2>${tag(c.state)}
  ${r?.demo?'<h3>Demonstrated in game</h3><p>'+escape(r.demo.observed)+'</p><h3>Still required</h3><p>'+escape(r.demo.remaining)+'</p>':''}
  <h3>Pass criteria</h3><p>${escape(c.test)}</p>
  <h3>${c.state==='pass'?'Verification':'Latest result'}</h3><p>${escape(r?.note||'No qualifying evidence has been recorded for this check.')}</p>
  ${r?'<p class="meta">'+date(r.at)+(r.review?' · '+escape(r.review):'')+'</p>':''}
  ${r?.milestone?'<p><strong>'+milestones[r.milestone].label+'</strong> · '+milestones[r.milestone].share+'% of this check’s estimated weight retained. With current activity, '+checkShare(c,signals[c.id])+'%. The pass criteria are still open.</p>':''}
  ${c.state==='pending'&&checkShare(c,signals[c.id])?'<p><strong>Activity detected</strong> · '+checkShare(c,signals[c.id])+'% estimated. The test still needs a reviewed result.</p>':''}
  ${c.state==='active'&&checkShare(c,signals[c.id])>checkShare(c)?'<p>Activity raised this check from '+checkShare(c)+'% to '+checkShare(c,signals[c.id])+'% of its weight. That extra credit can expire. The reviewed result stays on the tracker.</p>':''}
  ${proof?link(proof.href,'Review evidence at '+proof.revision.slice(0,7)):''}
  ${proof&&proof.revision!==r.revision&&/^[a-f0-9]{40}$/.test(r.revision)?link('commit/'+r.revision,'Tested revision '+r.revision.slice(0,7)):''}
  <button class="action" id="related">All ${escape(c.group.toLowerCase())} tests ${icon('right')}</button>`)
  $('#related').onclick=()=>{location.hash='tests?stage='+c.stage}
}
function policy(){
  const {people,percent}=teamScore(board,signals,latest.seimyOriginalPercent)
  const full=people.reduce((total,person)=>total+person.raw,0)
  const next=percent<90?90:100
  const gap=Math.max(0,Math.ceil((next-full)*1000-1e-7)/1000)
  const lanes=people.map(({name,raw,cap})=>
    '<p><strong>'+escape(name)+'</strong> · '+raw.toFixed(3)+' of '+cap+' points · '+
      Math.max(0,cap-raw).toFixed(3)+' remaining</p>').join('')
  const goal=percent===100?'Final approval recorded':gap===0?'Finish the remaining checks':
    gap.toFixed(3)+' points to '+next+'%'
  const breakdown='<div data-score-detail><h3>'+goal+'</h3>'+lanes+
    '<p>Full team total <strong>'+full.toFixed(3)+'</strong> · Displayed estimate <strong>'+
    percent.toFixed(1)+'%</strong>. Card values drop fractions separately. The team total keeps them until the final calculation.</p>'+
    '<p>'+board.totals.pass+' of '+board.checks.length+' checks passed. Final approval requires all checks on the same build.</p></div>'
  modal('<div class="cap">'+icon('badge')+' Release rules</div><h2 id="detail-title">How progress is scored</h2>'+breakdown+'<p>The main number is the weighted team estimate. The build queue groups features that share implementation work. Validation, sign-off and blockers each have their own queue. <strong>Scoring update</strong> · The same 72 verified checks and supporting work at PR #139 scored 71.1% before and 78.6% under the new build weights. The 7.5 point difference comes entirely from the formula. Every test and team allocation stays in place.</p><p><strong>Verified</strong> counts one point per passed check out of '+board.checks.length+'. A simulation can only pass its own test. Every result links to the code and revision reviewed.</p><p><strong>Team estimate</strong> adds project points from Hero (36), Seimy (36), Peace (13) and the shared modes group (15). Seimy covers her own open checks and the unfinished Peace and T26 groups. Hero covers the remaining gameplay, device, networking and release checks and coordinates integration. Each check counts once in its original group. The PR list shows authorship.</p><p>Seimy reported 44% of her original 50 points, or 22 project points. Her written handoff proposed 21. The 22 points cover the work already present in the first handoff. New progress earns a share of her remaining 14 points. Her card shows this gain separately. The report grants no verified passes.</p><p>Hero has 6 points for rollback, 5 online, 9 mechanics, 9 roster, 4 devices and 3 release. Peace has 8 content, 2 menu integration and 3 access. Modes has 4 stages, 3 friendlies, 3 practice, 2 replays and 3 compatibility. Each check belongs to one group. A pass earns its share. Before review, a specific Relay topic can show 10% of an unstarted check. A matching PR file can show 15%, rising to 20% on merge. These estimates never verify a check or change its test status. Blocked checks and approvals cannot gain activity credit.</p><p><strong>Active checks start at 25% of their share.</strong> Reviewed work keeps its share when feeds go quiet. Implementation earns 40%, isolated tests 50%, integrated simulation 75% and partial title tests 82.5%. A reviewed gameplay or presentation feature demonstrated twice on the full game earns 90% pending final validation. This requires two distinct runs on one revision and a recorded remaining test. Open the check for the source revision. Only the higher of this stage and the activity estimate counts.</p><p>The strongest matching GitHub signal adds 10 percentage points for an open or draft PR, or 15 for a merged PR or direct commit from the last seven days. Merged PRs keep their credit while listed. The same work only counts once on GitHub.</p><p>Starting from the same 25%, each distinct Relay machine with matching work in the last 24 hours adds 10 points to that check, up to 30. A file path or specific description must identify the check. Broad topics stay on the timeline. Activity can bring a check to 70% at most. Only test evidence can verify it.</p><p> Individual cards round down to tenths. The project adds the full values first, then rounds down once. Open each card’s point breakdown to see its fractions. Only all checks passing unlocks 100%.</p><p>All checks must pass on one reviewed build with real gameplay, online clients, both rollback modes, all movement and content tests, and approval from Hero. The open page checks every 30 seconds. Hourly bars count public commits, PR arrivals and merges in the feed. Times are local.</p>'+link('blob/hero/full-build/docs/PLAN.md','Read the full plan'))
}
let pendingSection=true
function route(resetScroll=true){
  if(!board)return
  const [slug,search]=location.hash.slice(1).split('?')
  const page=pages.includes(slug)?slug:'overview'
  const args=new URLSearchParams(search)
  for(const p of pages)$('#'+p).hidden=p!==page
  for(const a of $$('nav a')) if(a.hash==='#'+page)a.setAttribute('aria-current','page');else a.removeAttribute('aria-current')
  const c=find(args.get('check'))
  if(page==='activity'){
    const buttons=Array.from($$('#feeds button'))
    const requested=args.get('feed')
    feed=buttons.some(b=>b.dataset.view===requested)?requested:'all'
    for(const b of buttons)b.setAttribute('aria-pressed',b.dataset.view===feed?'true':'false')
    activity()
  }
  if(page==='tests'){
    for(const [key,el] of Object.entries(filters))el.value=args.get(key)||''
    if(!filters.stage.value)filters.stage.value=c?.stage||''
    if(!filters.status.value)filters.status.value=''
    tests()
  }
  if(c)detail(c)
  else if(popup.open)popup.close()
  if(slug==='blockers'){
    const target=$('#bottlenecks details[data-key="'+(args.get('gate')||'first-match').replace(/[^a-z0-9-]/g,'')+'"]')||$('#bottlenecks details')
    if(target)target.open=true
    $('#blockers').scrollIntoView()
  }
  else if(slug==='shootout')$('#shootout').scrollIntoView()
  else if(slug==='team-live'||slug==='crew'){
    const section=$('#'+slug)
    if(resetScroll)pendingSection=true
    if(pendingSection&&!section.hidden){
      section.scrollIntoView({block:'start'})
      pendingSection=false
    }
  }
  else if(slug==='gallery')$('#gallery').scrollIntoView()
  else if(resetScroll&&!c)window.scrollTo(0,0)
}
function close(){
  const [slug,search]=location.hash.slice(1).split('?')
  const args=new URLSearchParams(search)
  if(args.has('check')){
    const c=find(args.get('check'))
    args.delete('check')
    if(!args.size && c)args.set('stage',c.stage)
    history.replaceState(null,'',shareURL(slug,args))
  }
  popup.close()
}
function init(){
  defense($('#defense'))
  for(let i=0;i<=40;i++){
    const t=document.createElement('i');t.style.left=i*2.5+'%'
    if(i%10===0)t.textContent=i*2.5+'%'
    $('.ticks').append(t)
  }
  gallery($('#gallery'),[
    {src:'/shots/display.png',name:'Display diagnostic',caption:'All 147 draw packets were decoded in a 240-frame startup trace. No visible gameplay pixels reached the displays.',date:'2026-12-26T07:47:48Z'},
    {src:'/shots/native.png',name:'Native C++ comparison',caption:'Both optimization settings matched 26,624 cases. The linked builds matched for 300 startup frames with partial game data.',date:'2026-12-26T07:39:30Z'},
    {src:'/shots/network.png',name:'Two-player UDP',caption:'Windows test report. Both clients ran a synthetic game at four one-way delays, with an early-input control and a rematch.',date:'2026-12-26T05:47:30Z'},
    {src:'/shots/rewind.png',name:'Rollback timing',caption:'10,000 seven-frame corrections matched. Nine samples reached the 12 ms limit on this test build.',date:'2026-12-26T05:45:00Z'}
  ])
  $('#feeds').onclick=e=>{
    if(!e.target.dataset.view||!board)return
    feed=e.target.dataset.view
    history.replaceState(null,'',feed==='all'?'#activity':'#activity?feed='+feed)
    for(const button of $$('#feeds button'))button.setAttribute('aria-pressed',button===e.target?'true':'false')
    activity()
  }
  icons.github='<path fill="currentColor" stroke="none" d="M12 1a11 11 0 0 0-3.48 21.44c.55.1.75-.24.75-.53v-2.08c-3.06.66-3.7-1.3-3.7-1.3-.5-1.27-1.23-1.61-1.23-1.61-1-.68.08-.67.08-.67 1.11.08 1.69 1.14 1.69 1.14.98 1.68 2.58 1.2 3.21.92.1-.71.38-1.2.7-1.47-2.44-.28-5.01-1.22-5.01-5.44 0-1.2.43-2.18 1.13-2.95-.11-.28-.49-1.4.11-2.91 0 0 .93-.3 3.03 1.12a10.6 10.6 0 0 1 5.52 0c2.1-1.42 3.02-1.12 3.02-1.12.61 1.51.23 2.63.12 2.91.7.77 1.13 1.75 1.13 2.95 0 4.23-2.58 5.16-5.03 5.44.4.34.75 1.01.75 2.04v3.03c0 .29.2.64.76.53A11 11 0 0 0 12 1"/>'
  for(const el of $$('[data-i]'))el.innerHTML=icon(el.dataset.i)
  $('#status').add(new Option('All statuses',''))
  for(const [k,label] of Object.entries(labels))$('#status').add(new Option(label,k))
  for(const el of Object.values(filters))el.oninput=()=>{
    const args=new URLSearchParams()
    const current=new URLSearchParams(location.hash.split('?')[1])
    for(const key of ['owner','lead','work','batch'])if(current.get(key))args.set(key,current.get(key))
    for(const [k,f] of Object.entries(filters))if(f.value)args.set(k,f.value)
    history.replaceState(null,'',shareURL('tests',args))
    tests()
  }
  $('#rows').onclick=e=>{
    const btn=e.target.closest('[data-id]')
    if(!btn)return
    const args=new URLSearchParams(location.hash.split('?')[1])
    args.set('check',btn.dataset.id)
    history.replaceState(null,'',shareURL('tests',args))
    detail(find(btn.dataset.id))
  }
  $('#reset').onclick=()=>{history.replaceState(null,'','#tests');route(false)}
  $('#online').onclick=()=>{location.hash='tests?stage=online'}
  $$('.policy').forEach(b=>b.onclick=()=>board&&policy())
  $('.close').onclick=close
  popup.oncancel=e=>{e.preventDefault();close()}
  popup.onclick=e=>{
    const b=popup.getBoundingClientRect()
    if(e.target===popup && (e.clientX<b.left||e.clientX>b.right||e.clientY<b.top||e.clientY>b.bottom))close()
  }
  window.onhashchange=()=>route()
}
async function get(url) {
  const r=await fetch(url,{cache:'no-store',signal:AbortSignal.timeout(18000)})
  if(!r.ok)throw Error('Fetch failed')
  return r.json()
}
function render(report,evaluated=score(course,report,digest)) {
  board=evaluated
  blockers(board,labels,icon)
  latest=report
  overview()
  activity()
  route(false)
}
let lastBuild,teamWork=workSummary([]),prsAvailable=false,relayFeed=[]
let lastCards=''
let lastReceipt=''
function integration(data){
  relayFeed=(data.relayActivity||[]).map(r=>({at:new Date(r.at).toISOString(),from:'relay',symbol:'online',
    name:'Relay · local development',note:r.commits+' commit observations · '+r.updates+' work updates'}))
  if(data.buildStatus){
    const b=describeBuild(data.buildStatus)
    if(b)relayFeed.unshift({at:new Date(b.at).toISOString(),from:'relay',symbol:'online',name:'Relay · optimized PC build',note:b.label+' · '+b.steps})
  }
  relayFeed.sort((a,b)=>Date.parse(b.at)-Date.parse(a.at))
  const prs=data.pulls||[]
  const received=[...prs].filter(p=>p.created).sort((a,b)=>Date.parse(b.created)-Date.parse(a.created))[0]
  const current=prs.filter(p=>!p.merged)
  if(prs.length){
    const observed=(data.relayActivity||[]).reduce((n,r)=>n+Number(r.commits||0)+Number(r.updates||0),0)
    lastReceipt=(prs.length-current.length)+' merged · '+current.length+' open · '+(data.relay?observed+' Relay observations':'Relay unavailable')
  }
  const merged=prs.filter(p=>p.merged&&p.mergedAt).sort((a,b)=>Date.parse(b.mergedAt)-Date.parse(a.mergedAt))[0]
  const card=(kind,label,p,at,desc)=>'<a class="pr-event '+kind+'" target="_blank" rel="noopener" href="'+git+(p?'/pull/'+Number(p.id):'/pulls')+'">'+
    '<small>'+icon(kind==='done'?'pass':kind==='review'?'active':'github')+label+'</small><strong>'+escape(p?'#'+p.id+' · '+contributor(p.user):desc)+'</strong>'+
    '<span>'+escape(p?p.title:'View GitHub queue')+'</span><time>'+(at?date(at,true):'')+'</time></a>'
  const taking=current.find(p=>p.head&&reviewed[p.id]===p.head)
  const content=card('in','Received',received,received?.created,'Waiting for a PR')+
    card('review',taking?'Integration tests':current.length?'Awaiting review':'Review queue',taking||current[0],(taking||current[0])?.date,'Queue clear')+
    card('done','Merged',merged,merged?.mergedAt,'No merges recorded')+
    '<div class="pr-queue">'+(data.prOnline?'':'Last known PRs · ')+current.length+' open '+
      current.map(p=>'<a href="'+git+'/pull/'+Number(p.id)+'" target="_blank" rel="noopener" title="'+escape(p.title)+'">#'+Number(p.id)+'</a>').join('')+'</div>'
  $('#team-live').hidden=!prs.length&&!relayFeed.length
  $('#queue-jump').hidden=$('#team-live').hidden
  if(lastCards!==content){$('#pr-board').innerHTML=content;lastCards=content}
}
const reviewed={"2":"e51e01d53565134fe72f6887b8b93e6d9f691a1e","3":"95c716faad63dd3ee9dc9a6a75689bb412e7fcfa","4":"3a79b2af4cfa9b16769cd98b0d8f1a7960b2f720","5":"3665027d5f94891ccda7b87d599ef1544dc2788d","6":"07390753474d4f7a1721205e03e03dada1e30804","7":"054ef6d0514a70917ad23be7591cdb74523a013f","8":"ef9d4f92f2cb46e6d1ea03893fcad2a88cce58ea","9":"c42375db5e364bbc6c212c95f73d43b348d4cc45","11":"0d5e0a8a07640e66e1e309daf273f8e50ae2adec"}
function showBuild(record){
  const el=$('#build-status'), build=describeBuild(record)
  el.hidden=!build
  if(!build)return
  el.dataset.state=build.status
  el.querySelector('span').textContent=build.label
  el.querySelector('b').textContent=build.steps
  const meter=el.querySelector('progress'), stamp=el.querySelector('time')
  meter.max=build.total
  meter.value=build.done
  stamp.dateTime=new Date(build.at).toISOString()
  stamp.textContent=date(build.at,true)
}
async function sync() {
  const b=$('#sync')
  if(b.disabled)return
  b.disabled=true
  $('#sync span').textContent='Syncing'
  const notice=$('#notice')
  let state='Offline'
  try {
    if(!board) {
      const [plan,snapshot]=await Promise.all([get('/course.json'),get('/verified.json')])
      course=plan
      get('/runs.json').then(data=>{runs=data;if(board)overview()}).catch(()=>{})
      digest=await fingerprint(course)
      $('#stage').length=1
      for(const s of course.stages)$('#stage').add(new Option(s.name,s.id))
      render(snapshot)
    }
    let view
    try{view=sessionStorage.getItem(scoped)}catch{}
    const [data]=await Promise.all([get('/api/progress'),loadRows(view)])
    // Validate before mutating the live timeline, point bars or PR cards.
    // A failed fetch may still return HTTP 200 with the bundled fallback.
    if(!data.report||!Array.isArray(data.commits)||!Array.isArray(data.pulls))throw Error('Incomplete feed')
    const model=checkScoreModel(data.scoreModel)
    if(model!=='current'){
      state='Partial'
      notice.textContent=model==='reloading'?'Updating the scoring rules…':
        'The site and live feed use different scoring rules. Showing the last local estimate. Reload this tab to try again.'
      notice.hidden=false
      b.title=notice.textContent
      return false
    }
    const next=score(course,data.report,digest)
    const older=Date.parse(next.updated)<Date.parse(latest.updated)
    if(feedState(data)==='Offline')throw Error('All sources unavailable')
    if(Array.isArray(data.pulls)&&(data.pulls.length||data.feedOnline||data.prOnline)){
      hourly=activityHours(data.pulls,data.commits,Date.now())
      teamWork=workSummary(data.pulls,data.commits)
      pulls=pullActivity(data.pulls)
      prsAvailable=true
    }
    commits=data.commits.filter(c=>/^[a-f0-9]{40}$/.test(c.sha)&&typeof c.title==='string'&&Number.isFinite(Date.parse(c.at)))
    relay=!!data.relay
    branchOnline=!!data.branchOnline
    glory=data.glory||null
    if(!older)signals=data.signals||{}
    lastBuild=data.buildStatus
    integration(data)
    if(!older&&JSON.stringify(data.report)!==JSON.stringify(latest))render(data.report,next)
    else { overview();activity() }
    scoreChange()
    state=older?'Partial':feedState(data)
    notice.hidden=true
    const stamp=new Date(data.checkedAt||Date.now()).toLocaleTimeString()
    const refs=['main','hero'].flatMap(k=>/^[a-f0-9]{40}$/.test(data.heads?.[k])?[k+' '+data.heads[k].slice(0,7)]:[])
    const issues=[!data.branchOnline&&'Hero branch',data.mainOnline===false&&'main',
      (older||data.reportOnline===false)&&'test report',!data.relay&&'local activity',
      data.feedOnline===false&&'Relay feed',!data.prOnline&&'PR list'].filter(Boolean)
    b.title=['Last checked '+stamp,...refs,...(issues.length?['Waiting for '+issues.join(', ')]:[]),'Refresh'].join(' · ')
    $('#age').textContent=(state==='Live'?'Checked ':'Partial · ')+stamp+' · Report '+date(board.updated,true)
  }catch(e) {
    notice.textContent=board?'Showing the last checked snapshot. Live results are unavailable or could not be validated.':'Results unavailable. No progress can be verified until the report loads.'
    notice.hidden=false
    b.title='Check again'
  } finally {
    showBuild(lastBuild)
    $('#sync span').textContent=state
    b.classList.toggle('offline',state!=='Live')
    b.disabled=false
  }
  return state==='Live'
}
init()
$('#sync').onclick=startRefresh(sync)
