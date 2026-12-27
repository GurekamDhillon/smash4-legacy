// Share counters only. Compilation progress never contributes to the score.
export function buildStatus(row, now=Date.now()){
  if(!row)return null
  const {done,total,state,at}=row
  if(![done,total,at].every(Number.isSafeInteger)||done<0||total<1||total>100000||done>total||
     !['running','failed','linked'].includes(state)||(state==='linked'&&done!==total)||
     at>now+300000||at<=now-86400000)return null
  return {done,total,state,at}
}

export async function readBuild(store){
  try{return buildStatus(await store?.get('smash:optimized:build','json'))}
  catch{return null}
}

export function describeBuild(row,now=Date.now()){
  const value=buildStatus(row,now)
  if(!value)return null
  const {done,total,state,at}=value
  const status=state==='running'&&now-at>300000?'stale':state
  const label={running:'Compiling',stale:'Last reported',linked:'Linked',failed:'Build failed'}[status]
  return {...value,status,label,steps:done.toLocaleString('en-US')+' / '+total.toLocaleString('en-US')+' steps'}
}
