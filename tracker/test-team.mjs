import fs from 'node:fs'
import assert from 'node:assert/strict'
import {teamScore,checkShare} from './public/team-score.mjs'
import {score,fingerprint} from './public/rules.mjs'
const read=name=>JSON.parse(fs.readFileSync(new URL('./public/'+name+'.json',import.meta.url)))
const c=read('course'),r=read('verified'),b=score(c,r,await fingerprint(c))
const current=teamScore(b,{},r.seimyOriginalPercent)
console.log(current)
const blank={checks:b.checks.map(x=>({...x,state:'pending',evidence:undefined}))}
assert.equal(teamScore(blank).percent,0)
assert.equal(teamScore(blank,{},44).percent,22)
assert.equal(teamScore(blank,{},999).percent,0)
const menu=blank.checks.find(c=>c.id==='menu-navigation')
menu.state='active'
assert.equal(teamScore(blank,{[menu.id]:70}).people[2].points,0.7)
assert.equal(teamScore(blank,{[menu.id]:71}).people[2].points,0.2)
const documented=b.checks.filter(c=>c.evidence?.milestone)
assert.ok(documented.length)
for(const c of documented){
  const retained=checkShare(c)
  assert.ok(retained>=40&&retained<=70)
  assert.equal(checkShare(c,35),retained)
  assert.equal(checkShare(c,71),retained)
  assert.equal(checkShare(c,70),70)
  for(const state of ['blocked','pending','failed'])assert.equal(checkShare({...c,state},70),0)
  assert.equal(checkShare({...c,state:'pass'}),100)
}
for(const patch of [{proof:'../private'}, {revision:'old'}, {milestone:'pass'}, {state:'blocked'}]){
  const change=structuredClone(r)
  Object.assign(change.results[documented[0].id],patch)
  assert.throws(()=>score(c,change,r.course),/Invalid progress evidence/)
}
menu.state='pending'
const owned=new Set('legal-stages stage-collision stage-camera stage-blast-zones te-stages te-friendlies te-training te-replays vanilla-direct legacy-direct platform-regression'.split(' '))
for(const x of blank.checks){
  x.state='pass'
  assert.equal(teamScore(blank).people[3].raw>0,owned.has(x.id),x.id)
  assert.equal(teamScore(blank).people.filter(v=>v.raw>0).length,1,x.id)
  x.state='pending'
}
for(const x of blank.checks)x.state='pass'
assert.deepEqual(teamScore(blank,{},44).people.map(p=>p.points),[36,36,13,15])
assert.equal(teamScore(blank,{},44).percent,100)
for(const x of blank.checks){
  x.state='blocked'
  assert.ok(teamScore(blank,{},44).percent<100)
  x.state='pass'
}
console.log('PASS exclusive scope and every release gate')
