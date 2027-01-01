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
// The follow-up remains in the ledger, even if the external block clears.
rank.set('live-crossplay',1000)
export const titles={
  pass:'Verified',
  build:'Build now',verify:'Validate',approval:'Sign off',blocked:'Blocked'
}
// A batch groups existing IDs by common work. No batch awards points.
export const batches={
  fighters:['Live fighter state','Bind both seats to actions, ground contact and damage. Replay changed inputs.'],
  rollback:['Rollback & inputs','Profile restore and all seven steps. Compare confirmed state, audio and input order.'],
  ports:['Platforms & packaging','Build the missing native targets and check startup, saves and device support.'],
  render:['Rendering & speed','Trace the first divergent rematch draw and fix the missing texture updates.'],
  menus:['Menus & outfits','Connect controller navigation, outfit choices, portraits and settings.'],
  modes:['Stages & modes','Connect stage geometry, practice, rematches and replay controls.']
}
function batchFor(c,lead,owner){
  if(lead==='Hero'){
    if(['motion','combat','roster'].includes(c.stage)||c.id==='legacy-match')return 'fighters'
    if(['rollback','online'].includes(c.stage)||c.id==='gamecube-pad')return 'rollback'
    return 'ports'
  }
  if(owner==='T26')return 'modes'
  if(owner==='Peace'||['main-menu','fighter-select','stage-select'].includes(c.id))return 'menus'
  return 'render'
}
function next(c){
  if(c.state==='pass')return 'pass'
  if(c.state==='blocked')return 'blocked'
  if(c.kind==='approval')return 'approval'
  if(c.state==='active'&&c.evidence?.milestone==='demonstrated')return 'verify'
  return c.state!=='failed'&&validation.has(c.id)?'verify':'build'
}
export function finishPlan(checks,assignments){
  const bins=Object.fromEntries(Object.keys(titles).map(k=>[k,[]]))
  const leads=new Map(),owners=new Map()
  for(const [name,ids] of Object.entries(assignments)){
    for(const id of ids){leads.set(id,leadFor(name));owners.set(id,name)}
  }
  for(const c of checks){
    bins[next(c)].push(c.id)
  }
  for(const k of ['build','verify','approval','blocked']){
    bins[k].sort((a,b)=>(rank.get(a)??999)-(rank.get(b)??999))
  }
  const byId=new Map(checks.map(c=>[c.id,c]))
  const groups=Object.fromEntries(Object.keys(batches).map(k=>[k,[]]))
  for(const id of bins.build)groups[batchFor(byId.get(id),leads.get(id),owners.get(id))].push(id)
  return {bins,leads,groups,total:checks.length}
}

// A run can gather evidence across teams. It never sets a check's state.
export function sharedRuns(runs,checks){
  if(!Array.isArray(runs))return []
  const allowed=new Map(checks.filter(c=>c.kind!=='approval'&&c.id!=='live-crossplay').map(c=>[c.id,c]))
  const seen=new Set(),open=[]
  for(const r of runs){
    if(!r||!['Hero','Seimy','Peace'].includes(r.lead)||!['local','hardware','peers','review'].includes(r.needs)||
       ![r.name,r.task].every(v=>typeof v==='string'&&v.trim())||!Array.isArray(r.checks)||!r.checks.length)return []
    const pending=[]
    for(const id of r.checks){
      const c=allowed.get(id)
      if(!c||seen.has(id))return []
      seen.add(id)
      if(c.state!=='pass'&&c.state!=='blocked')pending.push(c)
    }
    if(pending.length)open.push({...r,checks:pending})
  }
  return open
}

export function workFilter(plan,key,group,batch){
  if(!Object.hasOwn(plan.bins,key))return group
  const ids=key==='build'&&Object.hasOwn(plan.groups,batch)?plan.groups[batch]:plan.bins[key]
  return new Set(ids.filter(id=>!group||group.has(id)))
}
