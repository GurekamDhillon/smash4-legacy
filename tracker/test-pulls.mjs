import assert from 'node:assert/strict'
import {openPulls,pullActivity,workSummary} from './public/pulls.mjs'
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
assert.equal(workSummary([peace,merged])[2].text,'0 open · 1 merged')
assert.equal(workSummary([peace,{...first,id:16,title:'[T26] Seed'}])[3].text,'1 tagged · author unconfirmed')
assert.equal(workSummary([{...first,user:'T26'}])[3].latest,undefined)
assert.equal(pullActivity([merged])[0].name,'Merged PR #15 · Menus')
console.log('PASS public fork activity, fixed links, deduplication, closure and field filtering')
