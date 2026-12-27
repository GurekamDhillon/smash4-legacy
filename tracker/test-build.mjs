import assert from 'node:assert/strict'
import {buildStatus,describeBuild,readBuild} from './public/build-status.mjs'

const now=Date.now(), row={done:516,total:1564,state:'running',at:now}
const calls=[]
assert.deepEqual(await readBuild({async get(...args){calls.push(args);return {...row,log:'private',machine:123}}}),row)
assert.deepEqual(calls,[['smash:optimized:build','json']])
assert.equal(await readBuild(),null)
assert.equal(await readBuild({get(){throw Error('offline')}}),null)
for(const update of [{done:1.5},{done:-1},{total:0},{total:100001},{total:515},{state:'linked'},
   {at:now-86400000},{at:now+300001},{at:'today'},{state:'unknown'}]){
  assert.equal(describeBuild({...row,...update},now),null)
}
assert.equal(buildStatus(null),null)
assert.equal(describeBuild(row,now).steps,'516 / 1,564 steps')
assert.equal(describeBuild(row,now+300001).status,'stale')
assert.equal(describeBuild({...row,state:'failed'},now+300001).status,'failed')
assert.equal(describeBuild({...row,state:'linked',done:row.total},now+300001).status,'linked')
console.log('PASS build progress allowlist, outage, stale, linked and failed states')
