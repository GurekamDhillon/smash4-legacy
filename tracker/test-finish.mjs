import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {score,fingerprint} from './public/rules.mjs'
import {teamScore} from './public/team-score.mjs'
import {finishPlan,coveragePercent,workFilter} from './public/finish.mjs'
const [course,report]=['course','verified'].map(k=>JSON.parse(readFileSync(new URL('./public/'+k+'.json',import.meta.url))))
const board=score(course,report,await fingerprint(course))
const team=teamScore(board,{},report.seimyOriginalPercent)
const plan=finishPlan(board.checks,team.assignments)
const {bins,leads,total}=plan
const sort=keys=>keys.flatMap(k=>bins[k]).sort()
const ids=board.checks.map(c=>c.id).sort()
assert.deepEqual(sort(['build','verify','approval','blocked','pass']),ids)
assert.deepEqual(sort(['pass','partial','integration','earlier']),ids)
assert.deepEqual(sort(['pass','partial','integration']),[...bins.covered].sort())
assert.deepEqual(bins.pass,board.checks.filter(c=>c.state==='pass').map(c=>c.id))
assert.equal(total,leads.size)
assert.deepEqual(team,teamScore(board,{},report.seimyOriginalPercent))
assert.equal(leads.get('legacy-match'),'Hero')
assert.equal(leads.get('te-replays'),'Seimy')
assert.equal(coveragePercent(9999,10000),'99.9')
assert.equal(coveragePercent(0,0),'0.0')
const fixture=[
  {id:'legacy-match',state:'active',evidence:{milestone:'integration'}},
  {id:'live-crossplay',state:'blocked',evidence:{milestone:'partial'}},
  {id:'release-approval',kind:'approval',state:'pending'},
  {id:'standard-pad',state:'active',evidence:{milestone:'partial'}},
  {id:'gamecube-pad',state:'active',evidence:{milestone:'fixture'}},
  {id:'linux',state:'failed',evidence:{milestone:'partial'}},
  {id:'verified',state:'pass'}]
const x=finishPlan(fixture,{Hero:fixture.map(c=>c.id)})
assert.deepEqual(x.bins.covered,['legacy-match','standard-pad','verified'])
assert.deepEqual(x.bins.build,['legacy-match','gamecube-pad','linux'])
assert.deepEqual(x.bins.approval,['release-approval'])
assert.deepEqual(x.bins.blocked,['live-crossplay'])
assert.deepEqual(x.bins.verify,['standard-pad'])
const subset=new Set(['legacy-match','live-crossplay'])
assert.deepEqual([...workFilter(x,'covered',subset)],['legacy-match'])
assert.equal(workFilter(x,'constructor',subset),subset)
assert.equal(workFilter(x,'__proto__',null),null)
console.log('PASS finish plan',total,Object.fromEntries(Object.entries(bins).map(([k,v])=>[k,v.length])))
