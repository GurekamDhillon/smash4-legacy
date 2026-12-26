// Dependencies are grouped around player outcomes. Their tests retain
// individual evidence states, including the one formal first-match blocker.
const groups=[
  ['01','Complete base title','base-content',['update-check','base-content','dlc-content'],
   'The US update and four base archives are enough to trace startup. The full base title is missing from the mounted files.',
   'Check for US base title 0005000010144F00 alongside v304. The new file check can reject an incomplete layout before starting a build.'],
  ['02','Visible gameplay','first-match',['vulkan-output','menu-boot','first-match','match-input'],
   'The native run submitted 398,518 draws in 2,400 frames. All 4,314 inspected display sources were empty. Controller input changed the commands.',
   'Render the first supported draw and compare it with the reference. The quick check uses two runs and 282 records. Keep the four-run comparison for sign-off.'],
  ['03','Online rollback','rollback-budget',['rollback-budget','rewind-match','live-subframe','online-120ms'],
   'Two simulated peers matched offline play after packet loss and rematches. Nine of 10,000 synthetic rewind samples reached or exceeded 12 ms. A live match is still required.',
   'Measure seven-frame replays in a match. Require zero mismatches and every restore under 12 ms. Repeat with early input on two independent machines.'],
  ['04','Legacy and Vanilla','vanilla-match',['launcher-profiles','profile-sync','direct-handshake','vanilla-match','legacy-match','vanilla-direct','legacy-direct'],
   'Legacy is the default. Vanilla matched the stock test guest for all 32 frames. Legacy recovered the same 32 frames after a seven-frame correction. Retail fighter bindings are still open.',
   'Compare Vanilla to the unmodified Wii U game. Swap modes, verify separate saves and play a direct match and rematch on two machines for each mode.']
]
const get=id=>document.getElementById(id)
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
    why.textContent=context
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
