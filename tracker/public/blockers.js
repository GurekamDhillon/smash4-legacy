// Dependencies are grouped around player outcomes. Their tests retain
// individual evidence states, including external dependencies.
const groups=[
  ['01','Complete base title','base-content',['update-check','base-content','dlc-content'],
   'The base game, update and DLC each need a separate check.',
   'Check the US base 0005000010144F00 on the owner’s machine, including code/app.xml, code/cross_f.rpx, content/movie and content/sound. Verify the update and DLC separately.'],
  ['02','Visible gameplay','first-match',['vulkan-output','menu-boot','first-match','match-input'],
   'We need continuous output and proof that each controller changes the intended fighter’s actions.',
   'Test continuous Vulkan output with full data and finish a two-controller game through results and rematch.'],
  ['03','Online rollback','rollback-budget',['rollback-budget','rewind-match','live-subframe','online-120ms'],
   'We still need measured corrections and matching state from a real match.',
   'Verify 10,000 real corrections. Each restore plus seven simulation steps must finish under 12 ms with zero differences. Test early input on and off on two PCs.'],
  ['04','Legacy and Vanilla','vanilla-match',['launcher-profiles','profile-sync','direct-handshake','vanilla-match','legacy-match','vanilla-direct','legacy-direct'],
   'Legacy and Vanilla each need a direct match and a rematch with separate saves and matching rules.',
   'Compare Vanilla to the unmodified Wii U game. Swap modes, verify separate saves and play a direct match and rematch on two machines for each mode.'],
  ['05','101% · 4Glory crossplay','live-crossplay',['live-crossplay'],
   'A real match must stay synchronized between this client and both 4Glory backends. The speed comparison and our local two-player tests cannot establish this.',
   'Finish the core game first. Then confirm the US update checksum and use authorized peers. Swap sides, force rollback, rematch, compare replays and refuse mismatched mods before play.']
]
const get=id=>document.getElementById(id)
// Use only scored results. A timeline post or a PR cannot qualify a check.
// Prefer the newest unresolved failure, then the newest work in this group.
// When entries share a report timestamp, the primary check wins the tie.
export function blockerEvidence(open,key){
  const priority=c=>Number(c.state==='blocked'||c.state==='failed')
  return open.filter(c=>c.state!=='pass'&&typeof c.evidence?.note==='string'&&c.evidence.note.trim()&&
    Number.isFinite(Date.parse(c.evidence.at))).sort((a,b)=>
      priority(b)-priority(a)||Date.parse(b.evidence.at)-Date.parse(a.evidence.at)||
      Number(b.id===key)-Number(a.id===key))[0]
}
export function blockers(board,labels,icon){
  const rows=get('bottlenecks'), old=rows.querySelector('details[open]')?.dataset.key
  const byId=new Map(board.checks.map(c=>[c.id,c]))
  rows.innerHTML=''
  for(const [n,title,key,ids,context,next] of groups){
    const open=ids.map(id=>byId.get(id)).filter(c=>c&&c.state!=='pass')
    if(!open.length)continue
    const detail=document.createElement('details')
    detail.name='major'
    detail.dataset.key=key
    const blocked=open.some(c=>c.state==='blocked'||c.state==='failed')
    const state=blocked?'blocked':open.some(c=>c.state==='active')?'active':'pending'
    detail.innerHTML='<summary><b>'+n+'</b><strong>'+title+'</strong><span class="tag '+state+'">'+(blocked?'Blocked':state==='active'?'In progress':'To test')+'</span>'+icon('right')+'</summary><div><p></p><p></p><div></div></div>'
    const [why,step]=detail.querySelectorAll('p')
    // The crossplay section also receives live release/compatibility data.
    const current=key==='live-crossplay'?null:blockerEvidence(open,key)
    why.textContent=current?.evidence.note||context
    if(current){
      const stamp=document.createElement('a')
      stamp.className='blocker-source'
      stamp.href='#tests?check='+current.id
      const date=new Date(current.evidence.at)
      const rev=current.evidence.revision
      const when=date.toLocaleString(undefined,{month:'short',day:'numeric',hour:'numeric',minute:'2-digit'})
      stamp.textContent=current.name+' · '+when+(/^[a-f0-9]{40}$/.test(rev)?' · '+rev.slice(0,7):'')
      stamp.title=date.toISOString()
      why.appendChild(stamp)
    }
    if(key==='live-crossplay')why.id='glory-status'
    step.textContent=next
    for(const c of open){
      const a=document.createElement('a')
      a.href='#tests?check='+c.id;a.textContent=c.name+' ↗'
      a.title=labels[c.state]
      step.nextElementSibling.appendChild(a)
    }
    if(key===old)detail.open=true
    rows.appendChild(detail)
  }
  get('blockers').hidden=!rows.children.length
}
