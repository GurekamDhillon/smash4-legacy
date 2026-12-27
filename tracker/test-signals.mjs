import assert from 'node:assert/strict'
import {localRows,estimate} from './signals.mjs'
const now=Date.parse('2026-12-26T06:00:00Z')
const people=[0,1,2,3].map(i=>({time:now,data:[
  {p:1,topics:['crouch'],changed:4,ahead:1,branch:'private-'+i,secret:'omit'},
  {p:2,topics:['DI'],changed:1,branch:'other project'}
],history:[{at:now-1,p:1,topics:['landing'],commit:now-1,message:'private'}]}))
const rows=localRows(people,[[{at:now,p:1,topics:['ASDI']}],[]],now)
assert.equal(rows.length,9)
assert.deepEqual(new Set(rows.map(r=>r.who)),new Set([0,1,2,3]))
assert.ok(rows.every(r=>!('message' in r)&&!('secret' in r)&&r.branch!=='other project'))
assert.deepEqual(localRows(people,[[],[]],now+86400000),[])
const course={stages:[{id:'combat',checks:['started','stuck','verified','untouched'].map(id=>({id}))}]}
const report={results:{started:{state:'active'},stuck:{state:'blocked'},verified:{state:'pass'}}}
const commit={at:new Date(now).toISOString(),title:'Add defensive SDI'}
const units=(c,r)=>estimate(course,report,c,r,now)
assert.equal(units([],[]),25)
assert.equal(units([],rows.filter(r=>r.who===1)),35)
assert.equal(units([],rows.filter(r=>r.who<2)),45)
assert.equal(units([],rows.filter(r=>r.who===3)),35)
assert.equal(units([],rows.filter(r=>r.who<3)),55)
assert.equal(units([],rows),55)
assert.equal(units([commit],[]),40)
assert.equal(units([commit,commit],[...rows,...rows,{...rows[0],who:4}]),70)
assert.equal(units([{...commit,merge:true}],[]),25)
assert.equal(units([{...commit,at:new Date(now-7*86400000).toISOString()}],[]),25)
report.results.started.state='blocked'
assert.equal(units([commit],rows),0)
console.log('PASS four Relay members, project and privacy filters, deduplication, expiry and estimate limits')
