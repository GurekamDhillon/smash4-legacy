// Bump together with any change to team weights, ownership or scoring rules.
// Long-lived tabs otherwise keep scoring new reports with the old JS modules.
export const scoreModel=2
export function checkScoreModel(version,win=window){
  if(version===scoreModel)return 'current'
  if(!Number.isSafeInteger(version)||version<1)return 'stale'
  try{
    // Remember the target across reloads and even alternating deployments.
    // If storage is blocked we cannot guarantee a bounded retry.
    const key='legacy-score-reload-'+version
    const store=win.sessionStorage
    if(store.getItem(key)!==null)return 'stale'
    store.setItem(key,'1')
    if(store.getItem(key)!=='1')return 'stale'
    win.location.reload()
    return 'reloading'
  }catch{return 'stale'}
}

// At most one request at a time. A resume during a slow or suspended
// request must still get a fresh response when that request settles.
export function startRefresh(sync, win=window, doc=document) {
  let interval, retry, running=false, queued=false, paused=false, failures=0, last=0
  const visible=()=>!paused&&!doc.hidden
  function stop(){
    win.clearInterval(interval)
    win.clearTimeout(retry)
    queued=false
  }
  async function refresh(){
    if(!visible())return
    if(running){queued=true;return}
    win.clearTimeout(retry)
    running=true
    let success=false
    try{success=await sync()}catch{}
    running=false
    last=Date.now()
    failures=success?0:failures+1
    if(!visible())return
    if(queued){queued=false;return refresh()}
    // Bound retries. Prolonged outages fall back to the normal heartbeat.
    if(failures===1)retry=win.setTimeout(refresh,5000)
  }
  function resume(){
    stop()
    if(!visible())return
    interval=win.setInterval(()=>{if(!running)refresh()},30000)
    refresh()
  }
  doc.addEventListener('visibilitychange',resume)
  win.addEventListener('pagehide',()=>{paused=true;stop()})
  win.addEventListener('pageshow',e=>{if(e.persisted){paused=false;resume()}})
  win.addEventListener('online',refresh)
  win.addEventListener('focus',()=>{if(!running&&Date.now()-last>=30000)refresh()})
  resume()
  return refresh
}

export function feedState(data){
  const live=data.branchOnline&&data.mainOnline!==false&&data.reportOnline!==false&&
    data.relay&&data.prOnline&&data.feedOnline!==false
  const available=data.branchOnline||data.mainOnline||data.prOnline||data.feedOnline||data.relay
  return live?'Live':available?'Partial':'Offline'
}
