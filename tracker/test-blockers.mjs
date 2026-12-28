import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {blockerEvidence} from './public/blockers.js'

const row=(id,state,day,note=id)=>({id,state,evidence:{note,at:`2026-12-${day}T19:30:00Z`}})
const key='rollback-budget'
const original=row(key,'active',20)
const other=row('rewind-match','active',21)
const open=[original,other]
assert.equal(blockerEvidence(open,key),other)
assert.equal(open[0],original)
assert.equal(blockerEvidence([other,row(key,'active',21)],key).id,key)
for(const status of ['blocked','failed']){
  const unresolved=row('online-120ms',status,19)
  assert.equal(blockerEvidence([...open,unresolved],key),unresolved)
}
assert.equal(blockerEvidence([{id:key,state:'pending'},row(key,'pass',25),
  row(key,'active',26,' '),row(key,'active',26,{}),row(key,'active',99)],key),undefined)
const publicReport=JSON.parse(readFileSync(new URL('./public/verified.json',import.meta.url)))
const fresh=structuredClone(publicReport.results[key])
fresh.note='Replacement after the next refresh'
const current={id:key,state:'active',evidence:fresh}
assert.equal(blockerEvidence([current],key).evidence.note,fresh.note)
console.log('PASS blocker update, priority, tie, missing evidence and closed checks')
