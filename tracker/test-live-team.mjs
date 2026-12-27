import assert from 'node:assert/strict'
import course from './public/course.json' with {type:'json'}
import report from './public/verified.json' with {type:'json'}
import {score,fingerprint} from './public/rules.mjs'
import {teamScore,checkShare} from './public/team-score.mjs'
import {evaluate,compact,withLiveTeam} from './live-team.mjs'

const now=Date.parse('2026-12-27T00:00:00Z')
const board=score(course,report,await fingerprint(course))
const baseline=compact(board,44)
const zero={...baseline,checks:baseline.checks.map(([id,s,k])=>[id,s,k,'pending',null])}
const current=evaluate(baseline,[],[],[],now)
assert.equal(current.percent,teamScore(board,{},44).percent)
assert.equal(evaluate(zero,[],[],[],now).people[1].points,22)
assert.equal(checkShare({state:'pending',kind:'approval'},20),0)
assert.equal(checkShare({state:'blocked',kind:'match'},20),0)
assert.equal(checkShare({state:'failed',kind:'match'},20),0)
const tasks=[
  ['live-subframe','host/early_input_rules.h','subframe rollback'],
  ['vulkan-output','runtime/gfx/vulkan_draw.cpp','Vulkan preview'],
  ['te-access','game/presentation/options.h','button remapping'],
  ['te-training','game/modes/practice.cpp','practice controls']
]
const items=[],local=[]
for(const [i,[id,file,topic]] of tasks.entries()){
  const pr={pr:true,id:100+i,date:new Date(now).toISOString(),title:'Update',head:'abcd'[i].repeat(40),
    user:'person'+i,ref:'feature',files:[file],implemented:[file]}
  const row={who:i,at:now,type:'commit',topics:[topic],branch:'private-test'}
  const change=(a,b)=>evaluate(zero,[],a,b,now)
  assert.equal(change([pr],[]).signals[id],15)
  assert.equal(change([{...pr,merged:true}],[]).signals[id],20)
  assert.equal(change([],[row]).signals[id],10)
  assert.equal(change([{...pr,closed:true}],[]).signals[id],undefined)
  assert.equal(change([{...pr,implemented:[],title:topic}],[]).signals[id],undefined)
  assert.equal(change([],[{...row,at:now-86400000}]).signals[id],undefined)
  assert.deepEqual(change([pr,pr],[row,row]),change([pr],[row]))
  // A single checkpoint improvement can be smaller than a displayed tenth.
  // Check ownership before rounding or applying the historical handoff.
  const blank={checks:board.checks.map(c=>({...c,state:'pending',evidence:null}))}
  assert.deepEqual(teamScore(blank,change([pr],[]).signals).people.filter(x=>x.raw>0).map(x=>x.name),
    [['Hero'],['Seimy'],['Peace'],['T26']][i])
  items.push(pr)
  local.push(row)
}
const tracker=evaluate(baseline,[],items,local,now)
const relay=withLiveTeam({commits:[],items,progress:{inputs:baseline}},local,now)
assert.deepEqual(relay.progress.people,tracker.people)
assert.equal(relay.progress.live,tracker.percent)
assert.ok(!JSON.stringify(relay).includes('private-test'))
const allDone={checks:board.checks.map(c=>({...c,state:'pass'}))}
assert.equal(teamScore(allDone,{},44).percent,100)
assert.ok(current.people[1].points>22 && current.people[1].points<=36)
const anchored=structuredClone(zero)
const vulkan=anchored.checks.find(c=>c[0]==='vulkan-output')
vulkan[3]='active'
assert.equal(evaluate(anchored,[],[],[],now).people[1].points,22)
vulkan[4]='partial'
assert.ok(evaluate(anchored,[],[],[],now).people[1].points>22)
console.log('PASS identical Relay and Legacy totals, four contributors, expiry, deletion, duplicate events and handoff gains')
