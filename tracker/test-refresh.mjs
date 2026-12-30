import assert from 'node:assert/strict'
import {startRefresh,feedState,scoreModel,checkScoreModel} from './public/refresh.mjs'
import {pullsURL,read} from './upstream.mjs'

const url=new URL(pullsURL)
assert.equal(url.searchParams.get('sort'),'updated')
assert.equal(url.searchParams.get('direction'),'desc')
const options=[]
assert.equal(await read(pullsURL,async(u,opts)=>{
  options.push(opts)
  return new Response('',{status:503})
}),null)
assert.equal(options[0].cf.cacheTtlByStatus['400-599'],-1)
const feeds={branchOnline:true,mainOnline:true,reportOnline:true,prOnline:true,relay:true,feedOnline:true}
assert.equal(feedState(feeds),'Live')
for(const key of Object.keys(feeds))assert.equal(feedState({...feeds,[key]:false}),'Partial')
assert.equal(feedState({}),'Offline')

const saved=new Map(),routes=[]
const href='https://local.invalid/?view=team#tests?owner=Hero&work=build'
const tab=()=>({
  sessionStorage:{getItem:key=>saved.get(key)??null,setItem:(key,value)=>saved.set(key,value)},
  location:{href,reload(){routes.push(this.href)}}
})
assert.equal(checkScoreModel(scoreModel,tab()),'current')
for(const invalid of [undefined,null,0,-1,'2',{},1.5])assert.equal(checkScoreModel(invalid,tab()),'stale')
assert.equal(checkScoreModel(scoreModel+1,tab()),'reloading')
assert.equal(checkScoreModel(scoreModel+1,tab()),'stale','new document still has stale modules')
assert.equal(checkScoreModel(scoreModel,tab()),'current')
assert.equal(checkScoreModel(scoreModel+2,tab()),'reloading')
assert.equal(checkScoreModel(scoreModel+1,tab()),'stale','alternating deployments must not loop')
assert.deepEqual(routes,[href,href])
const denied=()=>{throw Error('denied')}
for(const target of [
  {get sessionStorage(){return denied()}},
  {sessionStorage:{getItem:()=>null,setItem:denied}},
  {sessionStorage:{getItem:()=>null,setItem(){}}},
  {...tab(),location:{reload:denied}}
])assert.equal(checkScoreModel(scoreModel+3,target),'stale')
assert.equal(checkScoreModel(scoreModel+3,tab()),'stale','throwing reload still consumes the attempt')
assert.equal(routes.length,2)
console.log('PASS scoring model agreement, bounded same-route reload and blocked recovery')

const doc=Object.assign(new EventTarget(),{hidden:false})
const win=new EventTarget(),timers=new Map()
let serial=0
win.setTimeout=win.setInterval=(fn,delay)=>{
  timers.set(++serial,{fn,delay})
  return serial
}
win.clearTimeout=win.clearInterval=id=>timers.delete(id)
const fire=delay=>[...timers.values()].find(t=>t.delay===delay).fn()
let active=0,peak=0,calls=0,finish
const refresh=startRefresh(async()=>{
  calls++
  peak=Math.max(peak,++active)
  const result=await new Promise(resolve=>{finish=resolve})
  active--
  return result
},win,doc)
const settle=async result=>{finish(result);await new Promise(resolve=>setImmediate(resolve))}
assert.equal(calls,1)
doc.hidden=true
doc.dispatchEvent(new Event('visibilitychange'))
assert.equal(timers.size,0)
win.dispatchEvent(new Event('online'))
doc.hidden=false
doc.dispatchEvent(new Event('visibilitychange'))
win.dispatchEvent(new Event('online'))
assert.equal(calls,1)
await settle(true)
assert.equal(calls,2,'one queued request after a wake mid-fetch')
await settle(false)
fire(5000)
assert.equal(calls,3)
await settle(false)
assert.equal(timers.size,1,'back to normal after one quick retry')
fire(30000)
await settle(true)
assert.equal(calls,4)
win.dispatchEvent(new Event('pagehide'))
assert.equal(timers.size,0)
win.dispatchEvent(Object.assign(new Event('pageshow'),{persisted:true}))
assert.equal(calls,5)
await settle(true)
win.dispatchEvent(new Event('online'))
assert.equal(calls,6)
await settle(true)
refresh()
await settle(true)
assert.equal(calls,7)
assert.equal(peak,1)
console.log('PASS newest PRs, failure recovery, foreground wake, reconnect and single-flight refresh')
