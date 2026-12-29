import assert from 'node:assert/strict'
import {activityHours,activityTimeline,openPulls,publicPulls,pullActivity,workSummary,relaySummary} from './public/pulls.mjs'
{
  const entry=(id,at='2026-02-01T00:00:00Z')=>Object.freeze({id,at})
  const tests=Object.freeze([entry('first'),entry('old','2026-01-01T00:00:00Z'),
    entry('second','2026-01-31T19:00:00-05:00'),entry('last')])
  const prs=Object.freeze([entry('opened'),entry('merged')])
  const commits=Object.freeze([entry('newer','2026-02-02T00:00:00Z'),entry('a'),entry('b')])
  const relay=Object.freeze([entry('local')])
  const proof=activityTimeline(tests).slice(0,3)
  const combined=activityTimeline(tests,prs,commits,relay)
  assert.deepEqual(proof.map(e=>e.id),['last','second','first'])
  assert.deepEqual(combined.map(e=>e.id),['newer','last','second','first','opened','merged','a','b','local','old'])
  assert.deepEqual(combined.filter(e=>tests.includes(e)).slice(0,3),proof)
  assert.deepEqual(activityTimeline([],prs),prs)
  console.log('PASS proof and activity agree on tied tests without reordering PR, commit or local feeds')
}
const first={pr:true,id:15,date:'2026-12-26T21:22:30Z',draft:true,ref:'fork/menus',base:'main',
  title:'Add\noptions',user:'fork-author',body:'private',files:['private'],url:'javascript:alert(1)'}
const later={...first,date:'2026-12-26T21:23:30Z',draft:false}
assert.deepEqual(pullActivity([first]),[{
  at:'2026-12-26T21:22:30.000Z',from:'github',symbol:'github',
  url:'https://github.com/seiiimy/smash4-legacy/pull/15',
  name:'Draft PR #15 · Add options',note:'fork-author · fork/menus → main'
}])
const both=openPulls([first,later,first,{...first,id:2}])
assert.equal(both.length,2)
assert.equal(both[0].draft,false)
assert.equal(pullActivity(both)[0].name,'Open PR #15 · Add options')
assert.deepEqual(openPulls(both),both)
assert.ok(!JSON.stringify(both).includes('private'))
for(const change of [{merged:true},{closed:true}]){
  assert.deepEqual(openPulls([first,{...later,...change},later]),[])
}
for(const change of [{pr:false},{date:'bad'},{user:''},{ref:null},{title:1},{id:'15'},{id:'1" onclick="x'},{id:-1}]){
  assert.deepEqual(pullActivity([{...first,...change}]),[])
}
assert.deepEqual(pullActivity(null),[])
assert.deepEqual(pullActivity([null]),[])
const peace={...first,user:'GurekamDhillon',title:'Menus'}
const merged={...peace,merged:true,closed:true}
const direct={...merged,head:'a'.repeat(40),files:undefined}
const relay={...direct,files:['game/presentation/menu.cpp','private/secret'],areas:['tracker','unknown']}
const closed={...relay,merged:false}
for(const copy of [closed,relay,{...closed,closed:false}]){
  for(const rows of [[direct,copy],[copy,direct]]){
    assert.deepEqual(publicPulls(rows),[{...publicPulls([direct])[0],areas:['menus','tracker']}])
  }
}
for(const change of [{head:'b'.repeat(40)},{head:undefined},{head:[direct.head]},{base:'other'},{base:'main '},{base:''}]){
  assert.deepEqual(publicPulls([direct,{...closed,...change}]),publicPulls([direct]))
}
assert.deepEqual(publicPulls([{...direct,areas:['gameplay','menus']},relay])[0].areas,['menus','tracker','gameplay'])
for(const rows of [[first,closed],[closed,first]])assert.deepEqual(publicPulls(rows),[])
const reopened={...later,head:direct.head}
for(const rows of [[reopened,closed],[closed,reopened]])assert.deepEqual(publicPulls(rows),publicPulls([reopened]))
assert.equal(workSummary([peace,merged])[2].text,'0 open · 1 merged')
assert.deepEqual(workSummary([peace,merged])[2].recent.map(p=>p.merged),[true])
assert.deepEqual(workSummary([peace,{...first,id:16,title:'[T26] Seed'}])[3].recent,[])
assert.deepEqual(workSummary([26,27,32,7].map(id=>({...merged,id})))[2].recent.map(p=>p.id),[32,27,26])
assert.equal(workSummary([peace,{...first,id:16,title:'[T26] Seed'}])[3].text,'1 tagged · author unconfirmed')
assert.equal(workSummary([{...first,user:'T26'}])[3].latest,undefined)
assert.equal(workSummary([{...first,ref:'t26/modes'}])[3].latest.id,15)
assert.equal(workSummary([],[{author:'Hero88go',merge:false},{author:'Hero88go',merge:true}])[0].text,'1 commit')
const shared=openPulls([{...first, files:['runtime/driver/play.cpp','runtime/gfx/scanout.h','private/secret']}])
assert.deepEqual(shared[0].areas,['host','graphics'])
assert.deepEqual(openPulls(shared),shared)
assert.ok(!JSON.stringify(shared).includes('secret'))
assert.equal(pullActivity([merged])[0].name,'Merged PR #15 · Menus')
const recent={...merged,created:'2026-12-26T13:00:00Z',mergedAt:'2026-12-26T19:45:00Z'}
const c={sha:'1'.repeat(40),at:'2026-12-26T21:20:00Z',author:'hero88go'}
const hours=activityHours([recent,recent],[c,c,{...c,sha:'2'.repeat(40),merge:true},{...c,sha:'0'.repeat(40),at:'2026-12-25T21:15:00Z'}],Date.parse('2026-12-26T21:45:00Z'))
assert.equal(hours.get('Hero').reduce((a,b)=>a+b),1)
assert.equal(hours.get('Peace').reduce((a,b)=>a+b),2)
assert.equal(hours.get('T26').reduce((a,b)=>a+b),0)
const history=pullActivity([{...merged,created:'2026-12-25T12:30:00Z',mergedAt:'2026-12-26T12:30:00Z'}])
assert.deepEqual(history.map(e=>e.at),['2026-12-26T12:30:00.000Z','2026-12-25T12:30:00.000Z'])
assert.match(history[1].name,/Received PR/)
assert.deepEqual(relaySummary([{type:'snapshot',at:10},{type:'change',at:60000,branch:'secret',who:2},{type:'commit',at:60015}]),[{at:60000,commits:1,updates:1}])
console.log('PASS public fork activity, fixed links, deduplication, closure and field filtering')

assert.ok(pullActivity([{pr:true,id:25,date:'2026-12-25T00:00:00Z',user:'Hero88go',title:'Session test',ref:'topic'}]).some(e=>e.hero))
