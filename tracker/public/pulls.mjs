import {git} from './rules.mjs'

// The Relay endpoint includes issues, PR bodies and changed files. Keep only
// public display fields. A closed/merged copy supersedes an older open one.
const clean=(value,max)=>typeof value==='string'
  ? value.replace(/[\u0000-\u001f\u007f-\u009f\u202a-\u202e\u2066-\u2069]/g,' ').trim().slice(0,max)
  : ''

export function publicPulls(items){
  const byId=new Map()
  for(const p of Array.isArray(items)?items:[]){
    if(p?.pr!==true||!Number.isSafeInteger(p.id)||p.id<1||
       typeof p.date!=='string'||!Number.isFinite(Date.parse(p.date)))continue
    const earlier=byId.get(p.id)
    const closed=p.closed===true||p.merged===true
    if(earlier&&(earlier.time>Date.parse(p.date)||earlier.time===Date.parse(p.date)&&earlier.closed))continue
    const title=clean(p.title,180),user=clean(p.user,64),ref=clean(p.ref,100),base=clean(p.base,100)
    if((!closed||p.merged===true)&&(!title||!user||!ref))continue
    byId.set(p.id,{closed,time:Date.parse(p.date),item:{
      id:p.id,pr:true,date:new Date(p.date).toISOString(),draft:p.draft===true,merged:p.merged===true,user,ref,base,title
    }})
  }
  return [...byId.values()].filter(p=>!p.closed||p.item.merged).sort((a,b)=>b.time-a.time).map(p=>p.item)
}
export const openPulls=items=>publicPulls(items).filter(p=>!p.merged)
const authors=new Map([['hero88go','Hero'],['seiiimy','Seimy'],['gurekamdhillon','Peace']])
export const contributor=user=>authors.get(String(user).toLowerCase())||user
export function workSummary(items){
  const all=publicPulls(items)
  return ['Hero','Seimy','Peace','T26'].map(name=>{
    const mine=all.filter(p=>contributor(p.user)===name&&authors.has(p.user.toLowerCase()))
    const tagged=name==='T26'?all.filter(p=>!authors.has(p.user.toLowerCase())&&/^\[T26\]/i.test(p.title)):[]
    const active=mine.filter(p=>!p.merged).length
    return {name,latest:mine[0]||tagged[0],text:mine.length?
      active+' open · '+(mine.length-active)+' merged':tagged.length?
      tagged.length+' tagged · author unconfirmed':'Awaiting a linked PR'}
  })
}

// Rendered through the same escaped text path as commit entries. Never trust
// an upstream link or infer a team member from a fork's branch name.
export function pullActivity(items){
  return publicPulls(items).map(p=>({
    at:p.date,from:'github',symbol:'github',url:git+'/pull/'+p.id,
    name:(p.merged?'Merged PR #':p.draft?'Draft PR #':'Open PR #')+p.id+' · '+p.title,
    note:contributor(p.user)+' · '+p.ref+(p.base?' → '+p.base:'')
  }))
}
