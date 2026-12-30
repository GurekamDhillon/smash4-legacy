// Scheduling is deliberately independent of the release score. A feature
// can have simulated integration evidence and still need a live hookup.
import {leadFor} from './queues.mjs'

// Only known measurement or validation tasks can skip the build queue.
const validation=new Set([
  'repeat-match','vanilla-match','live-connection','standard-pad','cemu-parity',
  'audio-output','input-latency','refresh-latency','online-0ms','online-40ms',
  'online-80ms','online-120ms','live-rollback','live-subframe','legacy-cpu',
  'platform-regression','distribution-privacy'
])
const priority=[
  'legacy-match','movement-traces','fighter-fox','rollback-budget','rewind-output',
  'vulkan-output','repeat-match','sixty-fps','high-refresh','main-menu','fighter-select',
  'vanilla-match','live-connection','standard-pad','gamecube-pad','decision-lock',
  'pilot-approval','menu-approval','rollback-approval'
]
const rank=new Map(priority.map((id,i)=>[id,i]))
export const titles={
  covered:'Integration coverage',pass:'Verified',partial:'Partial game tests',
  integration:'Integrated simulations',earlier:'Earlier stages',
  build:'Build & connect',verify:'Run validation',approval:'Review & sign off',blocked:'Blocked'
}
function next(c){
  if(c.state==='pass')return null
  if(c.state==='blocked')return 'blocked'
  if(c.kind==='approval')return 'approval'
  return c.state!=='failed'&&validation.has(c.id)?'verify':'build'
}
export function finishPlan(checks,assignments){
  const bins=Object.fromEntries(Object.keys(titles).map(k=>[k,[]]))
  const leads=new Map()
  for(const [name,ids] of Object.entries(assignments)){
    for(const id of ids)leads.set(id,leadFor(name))
  }
  for(const c of checks){
    const key=c.state==='pass'?'pass':c.state==='active'&&
      ['integration','partial'].includes(c.evidence?.milestone)?c.evidence.milestone:'earlier'
    bins[key].push(c.id)
    if(key!=='earlier')bins.covered.push(c.id)
    const action=next(c)
    if(action)bins[action].push(c.id)
  }
  for(const k of ['build','verify','approval','blocked']){
    bins[k].sort((a,b)=>(rank.get(a)??999)-(rank.get(b)??999))
  }
  return {bins,leads,total:checks.length}
}
export function workFilter(plan,key,group){
  if(!Object.hasOwn(plan.bins,key))return group
  return new Set(plan.bins[key].filter(id=>!group||group.has(id)))
}
export function coveragePercent(n,total){
  // Never round a nonempty remainder to 100.
  return (total?Math.floor(n*1000/total)/10:0).toFixed(1)
}
