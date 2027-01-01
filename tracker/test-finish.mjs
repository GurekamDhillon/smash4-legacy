import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {score,fingerprint} from './public/rules.mjs'
import {teamScore,checkShare,remainingPoints} from './public/team-score.mjs'
import {finishPlan,workFilter,sharedRuns} from './public/finish.mjs'
const [course,report]=['course','verified'].map(k=>JSON.parse(readFileSync(new URL('./public/'+k+'.json',import.meta.url))))
const board=score(course,report,await fingerprint(course))
const team=teamScore(board,{},report.seimyOriginalPercent)
const plan=finishPlan(board.checks,team.assignments)
const {bins,leads,total}=plan
const sort=keys=>keys.flatMap(k=>bins[k]).sort()
const ids=board.checks.map(c=>c.id).sort()
assert.deepEqual(sort(['build','verify','approval','blocked','pass']),ids)
assert.deepEqual(bins.pass,board.checks.filter(c=>c.state==='pass').map(c=>c.id))
assert.equal(total,leads.size)
assert.deepEqual(Object.values(plan.groups).flat().sort(),[...bins.build].sort())
for(const [batch,items] of Object.entries(plan.groups)){
  assert.ok(new Set(items.map(id=>leads.get(id))).size<=1)
  assert.deepEqual([...workFilter(plan,'build',null,batch)],items)
  assert.deepEqual([...workFilter(plan,'verify',null,batch)],bins.verify)
}
assert.deepEqual([...workFilter(plan,'build',null,'constructor')],bins.build)
assert.ok(plan.groups.fighters.includes('legacy-match')||!bins.build.includes('legacy-match'))
assert.deepEqual(team,teamScore(board,{},report.seimyOriginalPercent))
const before=JSON.stringify(board)
const runs=JSON.parse(readFileSync(new URL('./public/runs.json',import.meta.url)))
const raw=board.checks.map(c=>({...c,state:'active'}))
assert.equal(sharedRuns(runs,raw).length,14)
assert.deepEqual(sharedRuns(runs,raw.map(c=>({...c,state:'pass'}))),[])
assert.deepEqual(sharedRuns([...runs,runs[0]],raw),[])
for(const id of ['release-approval','live-crossplay','unknown'])
  assert.deepEqual(sharedRuns([{...runs[0],checks:[id]}],raw),[])
const partial=raw.map(c=>({...c,state:c.id==='menu-navigation'?'blocked':c.id==='code-menu'?'pass':c.state}))
const filtered=sharedRuns(runs,partial)
assert.deepEqual(filtered.find(r=>r.name==='Mapped controls and buffers').checks.map(c=>c.id),['te-access'])
assert.deepEqual(filtered.find(r=>r.lead==='Peace').checks.map(c=>c.id),['costume-selection','te-outfits'])
assert.equal(filtered.find(r=>r.checks.some(c=>c.id==='te-friendlies')).lead,'Hero')
assert.equal(filtered.find(r=>r.checks.some(c=>c.id==='high-refresh')).lead,'Seimy')
// Load the browser module from its source with a stable URL for the relative import.
const moduleSource=readFileSync(new URL('./public/finish.js',import.meta.url),'utf8')
  .replace("'./finish.mjs'",JSON.stringify(new URL('./public/finish.mjs',import.meta.url).href))
const {runList}=await import('data:text/javascript;base64,'+Buffer.from(moduleSource).toString('base64'))
const original=JSON.stringify(filtered)
const html=runList(filtered,s=>s,new Map([['te-outfits',.5],['costume-selection',.5],['te-access',.4]]))
assert.ok(html.includes('≈ 1.00 pts left')&&html.includes('≈ 0.40 pts left'))
assert.ok(html.indexOf('Two-seat outfit binding')<html.indexOf('Mapped controls and buffers'))
assert.ok(!html.includes('check=code-menu')&&!html.includes('check=menu-navigation'))
assert.equal(JSON.stringify(filtered),original)
for(const input of [board,{checks:board.checks.map(c=>({...c,state:'pass'}))}]){
  for(const reported of [null,20,44,70,72]){
    const signals=Object.fromEntries(input.checks.map(c=>[c.id,c.state==='pending'?20:70]))
    const estimate=teamScore(input,signals,reported)
    const left=remainingPoints(input,signals,reported)
    assert.equal(left.size,total)
    for(const {name,cap,raw} of estimate.people){
      const allocated=estimate.assignments[name].reduce((sum,id)=>sum+left.get(id),0)
      assert.ok(Math.abs(cap-raw-allocated)<1e-8)
    }
    for(const c of input.checks){
      assert.ok(Number.isFinite(left.get(c.id))&&left.get(c.id)>=0)
      if(c.state==='pass')assert.equal(left.get(c.id),0)
    }
  }
}
assert.equal(JSON.stringify(board),before)
assert.equal(leads.get('legacy-match'),'Hero')
assert.equal(leads.get('te-replays'),'Seimy')
const fixture=[
  {id:'legacy-match',state:'active',evidence:{milestone:'integration'}},
  {id:'live-crossplay',state:'blocked',evidence:{milestone:'partial'}},
  {id:'release-approval',kind:'approval',state:'pending'},
  {id:'standard-pad',state:'active',evidence:{milestone:'partial'}},
  {id:'gamecube-pad',state:'active',evidence:{milestone:'fixture'}},
  {id:'linux',state:'failed',evidence:{milestone:'partial'}},
  {id:'wavedash-left',state:'active',evidence:{milestone:'demonstrated'}},
  {id:'verified',state:'pass'}]
const x=finishPlan(fixture,{Hero:fixture.map(c=>c.id)})
assert.equal(checkShare(fixture.find(c=>c.id==='wavedash-left'),70),90)
assert.deepEqual(x.bins.build,['legacy-match','gamecube-pad','linux'])
assert.deepEqual(x.bins.approval,['release-approval'])
assert.deepEqual(x.bins.blocked,['live-crossplay'])
for(const [state,bin] of [['blocked','blocked'],['pending','build'],['pass','pass']]){
  const checks=['live-crossplay','other-task'].map(id=>({id,state,stage:'online'}))
  const plan=finishPlan(checks,{Hero:checks.map(c=>c.id)})
  assert.equal(plan.total,2)
  assert.equal(plan.leads.get('live-crossplay'),'Hero')
  assert.deepEqual(plan.bins[bin],state==='pass' ? ['live-crossplay','other-task'] : ['other-task','live-crossplay'])
  assert.equal(checks[0].state,state)
}
assert.deepEqual(x.bins.verify,['standard-pad','wavedash-left'])
const subset=new Set(['legacy-match','live-crossplay'])
assert.deepEqual([...workFilter(x,'build',subset)],['legacy-match'])
assert.equal(workFilter(x,'constructor',subset),subset)
assert.equal(workFilter(x,'__proto__',null),null)
console.log('PASS finish plan',total,Object.fromEntries(Object.entries(bins).map(([k,v])=>[k,v.length])))
