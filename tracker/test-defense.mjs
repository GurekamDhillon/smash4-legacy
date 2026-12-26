import assert from 'node:assert/strict'
import {example} from './public/defense.mjs'
for(const t of [-1,0,1])for(const a of [25,45,80,90])for(const tumbles of [true,false]){
  const [m,w]=example(a,t,tumbles,2,true,true)
  assert.equal(m.theta,a+18*t)
  assert.equal(w.theta,tumbles?a+.17*180*t/Math.PI:a)
  assert.equal(m.speed,1)
  if(!tumbles||w.theta>=65)assert.equal(w.speed,1)
  assert.equal(m.sdi+m.asdi,15)
  assert.equal(w.sdi+w.asdi,5.33)
  assert.equal(m.knockback,2/3)
  assert.equal(w.knockback,.85)
}
assert.ok(example(25,1,true,0,false,false)[1].speed>1)
assert.ok(example(25,-1,true,0,false,false)[1].speed<1)
assert.throws(()=>example(500,0,false,0,false,false))
console.log('PASS 24 paired launch examples, vertical exclusion and speed direction')
