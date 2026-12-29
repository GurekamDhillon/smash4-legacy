import {git} from './rules.mjs'

// The Relay endpoint includes issues, PR bodies and changed files. Keep only
// public display fields. A closed/merged copy supersedes an older open one.
const clean=(value,max)=>typeof value==='string'
  ? value.replace(/[\u0000-\u001f\u007f-\u009f\u202a-\u202e\u2066-\u2069]/g,' ').trim().slice(0,max)
  : ''

const areas={
  host:/^runtime\/driver\/(?:play|arguments|headless)|^tools\/play\.py|^launcher\//,
  graphics:/^runtime\/gfx\/|^tests\/gfx\//,
  menus:/^(?:game|tests|tools)\/presentation\//,
  modes:/^(?:game|tests|tools)\/modes\//,
  rollback:/^net\/|^tests\/(?:session|rollback)\/|^runtime\/state\//,
  tracker:/^tracker\//,
  gameplay:/^game\/(?!presentation\/|modes\/)/
}

export function publicPulls(items){
  const byId=new Map()
  const areasByRevision=new Map()
  for(const p of Array.isArray(items)?items:[]){
    if(p?.pr!==true||!Number.isSafeInteger(p.id)||p.id<1||
       typeof p.date!=='string'||!Number.isFinite(Date.parse(p.date)))continue
    const earlier=byId.get(p.id)
    const closed=p.closed===true||p.merged===true
    const time=Date.parse(p.date),rank=p.merged===true?2:closed?1:0
    if(earlier&&earlier.time>time)continue
    const title=clean(p.title,180),user=clean(p.user,64),ref=clean(p.ref,100),base=clean(p.base,100)
    if((!closed||p.merged===true)&&(!title||!user||!ref))continue
    const dates={}
    const touched=Object.entries(areas).filter(([area,pattern])=>
      (Array.isArray(p.files)&&p.files.some(f=>typeof f==='string'&&pattern.test(f)))||
      (Array.isArray(p.areas)&&p.areas.includes(area))).map(([area])=>area)
    if(touched.length)dates.areas=touched
    for(const key of ['created','mergedAt'])if(typeof p[key]==='string'&&Number.isFinite(Date.parse(p[key])))dates[key]=new Date(p[key]).toISOString()
    if(typeof p.head==='string'&&/^[a-f0-9]{40}$/.test(p.head))dates.head=p.head
    // GitHub supplies status first, Relay supplies files. Share only allowlisted
    // labels for the same snapshot. Base is a moving ref, so never carry across dates.
    const revision=dates.head&&base&&base===p.base?JSON.stringify([p.id,time,dates.head,base]):null
    if(revision&&touched.length){
      const labels=areasByRevision.get(revision)||new Set()
      for(const area of touched)labels.add(area)
      areasByRevision.set(revision,labels)
    }
    // A newer reopening wins. Resolve simultaneous events by state, then source order.
    if(earlier&&earlier.time===time&&earlier.rank>=rank)continue
    byId.set(p.id,{closed,time,rank,revision,item:{
      ...dates,
      id:p.id,pr:true,date:new Date(p.date).toISOString(),draft:p.draft===true,merged:p.merged===true,user,ref,base,title
    }})
  }
  return [...byId.values()].filter(p=>!p.closed||p.item.merged).sort((a,b)=>b.time-a.time).map(({revision,item})=>{
    const labels=areasByRevision.get(revision)
    if(labels)item.areas=Object.keys(areas).filter(area=>labels.has(area))
    return item
  })
}
export const openPulls=items=>publicPulls(items).filter(p=>!p.merged)
const authors=new Map([['hero88go','Hero'],['seiiimy','Seimy'],['gurekamdhillon','Peace']])
export const contributor=user=>authors.get(String(user).toLowerCase())||user
// The ledger appends tests in publication order, often in one timestamped
// batch. Only ties between tests need reversing. Stable sorting keeps all
// other feeds in their supplied order and leaves the source arrays intact.
export function activityTimeline(tests,...feeds){
  return [...tests].reverse().concat(...feeds).sort((a,b)=>Date.parse(b.at)-Date.parse(a.at))
}
// File-level progress and personal activity answer different questions.
// Each observed public event occupies one time bucket, including PR merges.
export function activityHours(items,commits,now){
  const hour=3600000, edge=Math.floor(now/hour)
  const result=new Map(['Hero','Seimy','Peace','T26'].map(n=>[n,Array(24).fill(0)]))
  const seen=new Set()
  function add(id,user,at){
    const time=Date.parse(at), index=23+Math.floor(time/hour)-edge
    const series=result.get(authors.get(String(user).toLowerCase()))
    if(!series||!Number.isFinite(time)||time>now+5000||index<0||index>23||seen.has(id))return
    seen.add(id)
    series[index]++
  }
  const pulls=publicPulls(items)
  const owners=new Map(pulls.filter(p=>!p.merged).map(p=>[p.id,p.user]))
  for(const c of commits)if(!c.merge&&c.sha){
    // Unlinked revisions count as activity on a PR, never as a personal
    // commit by its owner. Known co-authors keep their own commit event.
    add(c.sha,c.author==='Contributor'&&owners.has(c.pr)?owners.get(c.pr):c.author,c.at)
  }
  for(const p of pulls){
    add('pr'+p.id,p.user,p.created)
    if(p.merged)add('merged'+p.id,p.user,p.mergedAt)
  }
  return result
}
export function workSummary(items,commits=[]){
  const all=publicPulls(items)
  return ['Hero','Seimy','Peace','T26'].map(name=>{
    const mine=all.filter(p=>contributor(p.user)===name&&authors.has(p.user.toLowerCase()))
    const tagged=name==='T26'?all.filter(p=>!authors.has(p.user.toLowerCase())&&(/^\[T26\]/i.test(p.title)||/^t26\//i.test(p.ref))):[]
    const direct=commits.filter(c=>!c.merge&&authors.get(String(c.author).toLowerCase())===name)
    const ids=new Set(mine.filter(p=>!p.merged).map(p=>p.id))
    const updates=new Set(commits.filter(c=>!c.merge&&c.author==='Contributor'&&ids.has(c.pr)).map(c=>c.sha))
    const active=mine.filter(p=>!p.merged).length
    const stats=[]
    if(direct.length)stats.push(direct.length+' commit'+(direct.length===1?'':'s'))
    if(mine.length)stats.push(active+' open · '+(mine.length-active)+' merged')
    if(updates.size)stats.push(updates.size+' PR update'+(updates.size===1?'':'s'))
    if(tagged.length)stats.push(tagged.length+' tagged · author unconfirmed')
    const recent=mine.slice().sort((a,b)=>Date.parse(b.mergedAt||b.date)-Date.parse(a.mergedAt||a.date)||b.id-a.id).slice(0,3)
    return {name,recent,latest:mine[0]||tagged[0],commit:direct[0],text:stats.join(' · ')||
      (name==='T26'?'Peace’s models ready · no T26 submission seen':'No public changes seen')}
  })
}

// Rendered through the same escaped text path as commit entries. Never trust
// an upstream link or infer a team member from a fork's branch name.
export function pullActivity(items){
  return publicPulls(items).flatMap(p=>{
    const latest={
    ...(contributor(p.user)==='Hero'?{hero:true}:{}),
    at:p.merged&&p.mergedAt||p.date,from:'github',symbol:'github',url:git+'/pull/'+p.id,
    name:(p.merged?'Merged PR #':p.draft?'Draft PR #':'Open PR #')+p.id+' · '+p.title,
    note:contributor(p.user)+' · '+p.ref+(p.base?' → '+p.base:'')
    }
    if(p.created&&p.created!==latest.at)return [latest,{...latest,at:p.created,name:'Received PR #'+p.id+' · '+p.title}]
    return [latest]
  })
}

// Public summary of pre-push traffic. Suppress names, paths, messages, topics and refs.
export function relaySummary(rows){
  const byMinute=new Map()
  for(const {type,at} of rows||[]){
    if(!['change','commit','activity'].includes(type)||!Number.isSafeInteger(at))continue
    const bucket=Math.floor(at/60000)*60000
    const entry=byMinute.get(bucket)||{at:bucket,commits:0,updates:0}
    entry[type==='commit'?'commits':'updates']++
    byMinute.set(bucket,entry)
  }
  return [...byMinute.values()].sort((a,b)=>b.at-a.at).slice(0,32)
}
