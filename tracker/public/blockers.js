// Dependencies are grouped around player outcomes. Their tests retain
// individual evidence states, including external dependencies.
const groups=[
  ['01','Complete base title','base-content',['update-check','base-content','dlc-content'],
   'The Rivals 2 extract supplied dt00, dt01, ls and resource. The US v304 update supplies the executable. The loader still needs a matching base title and its original media.',
   'Find US base 0005000010144F00 with code/app.xml, code/cross_f.rpx, content/movie and content/sound. The opening movie and menu audio were missing during startup.'],
  ['02','Visible gameplay','first-match',['vulkan-output','menu-boot','first-match','match-input'],
   'Hero reproduced Seimy’s match on partial data. All ten CPU previews showed an image, including GO and both paused frames. All 220 compared frames matched the run without the preview. The standard display path still produced blank frames.',
   'Test continuous Vulkan output with full data and finish a two-controller game through results and rematch.'],
  ['03','Online rollback','rollback-budget',['rollback-budget','rewind-match','live-subframe','online-120ms'],
   'Hero reduced the median number of pages restored from 9,290.5 to 1,472. In a separate partial-title test, all 30 timed corrections missed 12 ms. The median was 99.872 ms. Replay and state checks still dominate the full diagnostic.',
   'Reduce restore and replay time, then repeat in a full match on two independent machines with early input on and off. Every correction must match and finish under 12 ms.'],
  ['04','Legacy and Vanilla','vanilla-match',['launcher-profiles','profile-sync','direct-handshake','vanilla-match','legacy-match','vanilla-direct','legacy-direct'],
   'Legacy is the default. Two local peers using simulated XInput completed a game and rematch in each profile. Confirmed state, output and inputs agreed. Retail fighter bindings and two separate PCs still need testing.',
   'Compare Vanilla to the unmodified Wii U game. Swap modes, verify separate saves and play a direct match and rematch on two machines for each mode.'],
  ['05','4Glory crossplay','live-crossplay',['live-crossplay'],
   'A real match must stay synchronized between this client and both 4Glory backends. The speed comparison and our local two-player tests cannot establish this.',
   'Confirm the US update checksum and use authorized peers. Swap sides, force rollback, rematch, compare replays and refuse mismatched mods before play.']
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
