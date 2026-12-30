import assert from 'node:assert/strict'
import course from './public/course.json' with {type:'json'}
import report from './public/verified.json' with {type:'json'}
import {score,fingerprint} from './public/rules.mjs'
import {teamScore,checkShare} from './public/team-score.mjs'
import {evaluate,compact,withLiveTeam} from './live-team.mjs'
import {timelineCommits} from './branch-activity.mjs'
import {publicPulls,activityHours,workSummary} from './public/pulls.mjs'
import {read,pullsURL} from './upstream.mjs'

const now=Date.parse('2026-12-27T00:00:00Z')
const largePRList=async()=>Response.json(Array.from({length:36},(_,i)=>({number:i+1,body:'x'.repeat(17700)})))
assert.equal((await read(pullsURL,largePRList)).at(-1).number,36)
assert.equal(await read('https://raw.githubusercontent.com/test/report',largePRList),null)
assert.equal(await read(pullsURL,async()=>Response.json('x'.repeat(2000000))),null)
assert.equal(await read(pullsURL,async()=>new Response('',{status:503})),null)
// Simulate a longer journal on both branch fallback paths and a pinned build.
{
  const base='https://raw.githubusercontent.com/seiiimy/smash4-legacy/'
  const path='/tracker/public/verified.json'
  const raw=JSON.stringify(report).padEnd(610000)
  for(const head of ['a'.repeat(40),'refs/heads/main','refs/heads/hero/full-build']){
    const url=base+head+path
    assert.deepEqual(await read(url,async()=>new Response(raw)),report)
    assert.equal(await read(url,async()=>new Response(raw.padEnd(2000001))),null)
    assert.equal(await read(url+'.bak',async()=>new Response(raw)),null)
  }
}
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
// Peace's stacked PRs can both include the same commit, including commits
// by Hero. Credit the actual author once while preserving the open PR label.
const draft={...items[2],draft:true,user:'gurekamdhillon'}
const stack={...draft,id:120,head:'e'.repeat(40)}
const edit={pr:draft.id,id:'f'.repeat(40),date:draft.date,title:'A change\nextra',user:'Hero88go',body:'sensitive'}
const draftRows=[draft,stack]
const revisions=[edit,{...edit,pr:120},{...edit,id:stack.head,pr:120,user:'gurekamdhillon'}]
const timeline=timelineCommits([],publicPulls(draftRows),draftRows,revisions)
assert.equal(timeline.length,2)
assert.equal(timeline[0].branch,'PR #102')
assert.equal(timeline[0].title,'A change')
assert.ok(!JSON.stringify(timeline).includes('sensitive'))
const hourly=activityHours([],timeline,now)
assert.equal(hourly.get('Hero').at(-1),1)
assert.equal(hourly.get('Peace').at(-1),1)
const unlinked=timelineCommits([],publicPulls(draftRows),draftRows,[{...edit,user:'Contributor'}])
assert.equal(unlinked[0].author,'Contributor')
assert.equal(activityHours(draftRows,unlinked,now).get('Peace').at(-1),1)
assert.equal(workSummary(draftRows,unlinked)[2].text,'2 open · 0 merged · 1 PR update')
assert.equal(workSummary(draftRows,unlinked)[2].commit,undefined)
const main=[{...timeline[0],branch:'main'}]
assert.deepEqual(timelineCommits(main,publicPulls(draftRows),draftRows,[edit]),main)
for(const updated of [{head:'9'.repeat(40)},{closed:true},{merged:true}]){
  const latest=publicPulls([{...draft,...updated}])
  assert.deepEqual(timelineCommits([],latest,[draft],[edit]),[])
}
assert.deepEqual(timelineCommits([],publicPulls(draftRows),draftRows,[
  {...edit,pr:0},{...edit,id:'invalid'},{...edit,date:'bad date'},null
]),[])
const richer=withLiveTeam({commits:[],items,pullCommits:revisions,progress:{inputs:baseline}},local,now)
assert.equal(richer.progress.live,relay.progress.live)
assert.deepEqual(richer.progress.people,relay.progress.people)
console.log('PASS identical Relay and Legacy totals, four contributors, expiry, deletion, duplicate events and handoff gains')
