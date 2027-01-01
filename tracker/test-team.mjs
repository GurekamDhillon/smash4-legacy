import {queues} from './public/queues.mjs'
import fs from 'node:fs'
import assert from 'node:assert/strict'
import {teamScore,teamBreakdown,checkShare} from './public/team-score.mjs'
import {evidenceLink,score,fingerprint} from './public/rules.mjs'
const read=name=>JSON.parse(fs.readFileSync(new URL('./public/'+name+'.json',import.meta.url)))
const c=read('course'),r=read('verified'),b=score(c,r,await fingerprint(c))
const current=teamScore(b,{},r.seimyOriginalPercent)
const run='1'.repeat(40), report='2'.repeat(40), demo='3'.repeat(40)
const record={revision:run,proof:'tests/driver/save-restart-review.md'}
assert.equal(evidenceLink(record).href,'blob/'+run+'/'+record.proof)
assert.equal(evidenceLink({...record,proofRevision:report}).href,'blob/'+report+'/'+record.proof)
assert.equal(evidenceLink({...record,proofRevision:report,demo:{proofRevision:demo}}).revision,demo)
for(const change of [{proofRevision:'old'},{proof:'../private'},{proof:'private/trace'}, {proof:'//path'}])
  assert.equal(evidenceLink({...record,...change}),null)
assert.equal(evidenceLink(null),null)
for(const evidence of Object.values(r.results).filter(v=>v.proofRevision))
  assert.equal(evidenceLink(evidence)?.revision,evidence.proofRevision)
assert.deepEqual(Object.values(current.assignments).flat().sort(),b.checks.map(x=>x.id).sort())
for(const [owner,id] of Object.entries({Hero:'rollback-budget',Seimy:'vulkan-output',Peace:'menu-navigation',T26:'legal-stages'}))
  assert.ok(current.assignments[owner].includes(id))
// Two owners with sub-tenth fractions must contribute their combined value.
const example=structuredClone(b)
for(const row of example.checks)row.state='pending'
for(const id of ['te-training','te-friendlies','portrait-art']) {
  const row=example.checks.find(x=>x.id===id)
  row.state='active'
  row.evidence={milestone:'partial'}
}
const fractions=teamScore(example)
assert.deepEqual(fractions.people.map(p=>p.points),[0,0,1.6,4.9])
assert.equal(fractions.percent,6.6)
assert.equal(teamScore(example,{},44).percent,28.6)
const original=structuredClone(current)
const lanes=queues(b.checks,current.assignments)
assert.deepEqual(current,original)
assert.deepEqual([...lanes.Hero.ids,...lanes.Seimy.ids].sort(),b.checks.filter(x=>x.state!=='pass').map(x=>x.id).sort())
for(const [key,owners] of Object.entries({Hero:['Hero'],Seimy:['Seimy','Peace','T26']})){
  const lane=lanes[key]
  const scope=new Set(owners.flatMap(o=>current.assignments[o]))
  assert.deepEqual(lane.groups.map(g=>g.name),owners)
  assert.equal(lane.groups.reduce((n,g)=>n+g.count,0),lane.ids.size)
  assert.ok([...lane.ids].every(id=>scope.has(id)))
  assert.equal(lane.active,b.checks.filter(x=>scope.has(x.id)&&x.state==='active').length)
  assert.equal(lane.blocked,b.checks.filter(x=>scope.has(x.id)&&x.state==='blocked').length)
  console.log(key,lane.ids.size,lane.groups)
}
const passing=queues(b.checks.map(x=>({...x,state:'pass'})),current.assignments)
assert.equal(passing.Hero.ids.size+passing.Seimy.ids.size,0)
console.log(current)
const blank={checks:b.checks.map(x=>({...x,state:'pending',evidence:undefined}))}
assert.equal(teamScore(blank).percent,0)
assert.equal(teamScore(blank,{},44).percent,22)
assert.equal(teamScore(blank,{},999).percent,0)
// An updated report covers the same original half. An increase cannot erase
// or re-award progress already tracked against the handoff.
const handoff=structuredClone(blank)
for(const id of ['main-menu','fighter-select','stage-select'])
  handoff.checks.find(c=>c.id===id).state='pass'
const seimy=claim=>teamScore(handoff,{},claim).people[1]
const tracked=seimy(44).raw
assert.ok(tracked>23&&tracked<24)
for(const claim of [44,45,46,47,48,72])
  assert.equal(seimy(claim).raw,Math.max(tracked,claim/2))
assert.equal(seimy(45).points,seimy(44).points)
assert.equal(seimy(46).points,seimy(44).points)
assert.ok(seimy(46).detail.includes('tracked'))
assert.equal(seimy(48).detail,'48% reported on original 50')
assert.equal(seimy(43).raw,21.5)
assert.equal(seimy(null).raw,seimy(73).raw)
assert.ok(seimy(null).raw<22)
const menu=blank.checks.find(c=>c.id==='menu-navigation')
menu.state='active'
assert.equal(teamScore(blank,{[menu.id]:70}).people[2].points,0.7)
assert.equal(teamScore(blank,{[menu.id]:71}).people[2].points,0.2)
const documented=b.checks.filter(c=>c.evidence?.milestone)
assert.ok(documented.length)
for(const c of documented){
  const retained=checkShare(c)
  if(c.evidence.milestone==='demonstrated'){
    assert.equal(retained,90)
    const proof=fs.readFileSync(new URL('../'+c.evidence.proof,import.meta.url),'utf8')
    const {observed,remaining,runs}=c.evidence.demo
    for(const item of [c.id,c.evidence.revision,observed,remaining,...runs.map(run=>run.receipt)])
      assert.ok(proof.includes(item),'Missing demonstration evidence for '+c.id)
  }else assert.equal(retained,{code:40,fixture:50,integration:75,partial:82.5}[c.evidence.milestone])
  assert.equal(checkShare(c,35),retained)
  assert.equal(checkShare(c,71),retained)
  assert.equal(checkShare(c,70),Math.max(retained,70))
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

// UI numbers come from raw group weights. They never round individual
// checkpoints or add the handoff a second time to the retained total.
const pending={checks:blank.checks.map(c=>({...c,state:"pending"}))}
for(const [source,signals,claim] of [[b,{},r.seimyOriginalPercent],[pending,{},44],
  [pending,{'menu-navigation':35,'legal-stages':15},null],[b,{'base-content':40},44]]){
  const view=teamBreakdown(source,signals,claim)
  assert.deepEqual(view.current,teamScore(source,signals,claim))
  assert.deepEqual(view.retained,teamScore(source,{},claim))
  for(const owner of view.current.people){
    const {groups,base,activity,adjustment,raw}=view.details[owner.name]
    const assigned=source.checks.filter(check=>view.current.assignments[owner.name].includes(check.id))
    const total=key=>groups.reduce((sum,g)=>sum+g[key],0)
    assert.ok(groups.every(g=>g.label&&g.raw>=0&&g.raw<=g.cap))
    assert.equal(total('cap'),owner.cap)
    assert.equal(total('count'),assigned.length)
    assert.equal(total('passed'),assigned.filter(c=>c.state==='pass').length)
    assert.ok(Math.abs(total('raw')+adjustment-owner.raw)<1e-9)
    assert.ok(Math.abs(base+activity-raw)<1e-9)
    if(owner.name!=='Seimy'||claim===null)assert.equal(adjustment,0)
  }
}
assert.equal(teamBreakdown(pending,{},44).details.Seimy.adjustment,22)
console.log('PASS group totals, retained points, activity, handoff, owner caps and pass counts')
