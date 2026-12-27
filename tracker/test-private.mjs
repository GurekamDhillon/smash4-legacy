import assert from 'node:assert/strict'
import {createHash,randomBytes} from 'node:crypto'
import {onRequestGet} from './functions/api/team.js'
import {estimate} from './signals.mjs'

const credentials=Array.from({length:4},()=>randomBytes(32).toString('hex'))
const now=Date.now(),keys=[]
const other={at:now,p:0,branch:'other-project',topics:['unrelated']}
const digest=k=>createHash('sha256').update(k).digest('hex')
const registrations={peace:{viewHash:digest(credentials[2])},t26:{viewHash:digest(credentials[3])}}
const env={
  VIEW_HASHES:credentials.slice(0,2).map(digest).join(','),
  STATUS:{async get(key,type){
    assert.equal(type,'json')
    if(key==='smash:peace:registration'||key==='smash:t26:registration'){
      const registration=registrations[key.split(':')[1]]
      if(registration instanceof Error)throw registration
      return registration
    }
    keys.push(key)
    if(key==='user2'||key==='user3')return {time:now,
      data:[other,{p:1,branch:'local-menu',changed:1,topics:['Menus & HUD'],secret:'omit'}],
      history:[other,{at:now-1,p:1,commit:now-1,topics:['Fighter select'],message:'omit'}]}
    if(key==='activity:2'||key==='activity:3')return [other,{p:1,at:now,topics:['Menus & HUD']},{p:1,at:now-86400000,topics:['expired']}]
    return null
  }}
}
const call=token=>onRequestGet({env,request:new Request('https://example.invalid/api/team',{headers:{Authorization:'Bearer '+token}})})
for(const token of ['missing','0'.repeat(64)])assert.equal((await call(token)).status,401)
for(const invalid of [null,{},new Error('unavailable')]){
  for(const [i,id] of [[2,'peace'],[3,'t26']]){
    registrations[id]=invalid
    assert.equal((await call(credentials[i])).status,401)
    registrations[id]={viewHash:digest(credentials[i])}
  }
}
assert.deepEqual(keys,[])
for(const token of credentials){
  keys.length=0
  const response=await call(token)
  assert.equal(response.status,200)
  assert.match(response.headers.get('Cache-Control'),/no-store/)
  const {rows}=await response.json()
  assert.deepEqual(keys.sort(),['activity:0','activity:1','activity:2','activity:3','user0','user1','user2','user3'])
  assert.equal(rows.length,6)
  for(const i of [2,3])assert.deepEqual(rows.filter(r=>r.who===i).map(r=>r.type).sort(),['activity','commit','snapshot'])
  assert.doesNotMatch(JSON.stringify(rows),/other-project|unrelated|expired|omit/)
  const signals={}
  const checks=[{id:'fighter-select'},{id:'te-training'}]
  const results=Object.fromEntries(checks.map(c=>[c.id,{state:'active'}]))
  estimate({stages:[{id:'style',checks}]},{results},[],rows,now,signals)
  assert.deepEqual(signals,{'fighter-select':45,'te-training':25})
}
console.log('PASS all four private view slots, pre-push commit, project isolation and expiry')
