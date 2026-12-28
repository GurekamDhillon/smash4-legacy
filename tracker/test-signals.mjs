import assert from 'node:assert/strict'
import {localRows,estimate,pullEvidence} from './signals.mjs'
import {publicPulls} from './public/pulls.mjs'
const now=Date.parse('2026-12-26T06:00:00Z')
const people=[0,1,2,3].map(i=>({time:now,data:[
  {p:1,topics:['Smash DI'],changed:4,ahead:1,branch:'private-'+i,secret:'omit'},
  {p:2,topics:['DI'],changed:1,branch:'other project'}
],history:[{at:now-1,p:1,topics:['landing'],commit:now-1,message:'private'}]}))
const rows=localRows(people,[[{at:now,p:1,topics:['ASDI']}],[]],now)
assert.equal(rows.length,9)
assert.deepEqual(new Set(rows.map(r=>r.who)),new Set([0,1,2,3]))
assert.ok(rows.every(r=>!('message' in r)&&!('secret' in r)&&r.branch!=='other project'))
assert.deepEqual(localRows(people,[[],[]],now+86400000),[])
const course={stages:[{id:'combat',checks:['smash-di','stuck','verified','untouched'].map(id=>({id}))}]}
const report={results:{'smash-di':{state:'active'},stuck:{state:'blocked'},verified:{state:'pass'}}}
const commit={at:new Date(now).toISOString(),title:'Add defensive SDI'}
const units=(c,r)=>estimate(course,report,c,r,now)
assert.equal(units([],[]),25)
assert.equal(units([],rows.filter(r=>r.who===1)),35)
assert.equal(units([],rows.filter(r=>r.who<2)),45)
assert.equal(units([],rows.filter(r=>r.who===3)),35)
assert.equal(units([],rows.filter(r=>r.who<3)),55)
assert.equal(units([],rows),55)
assert.equal(units([commit],[]),40)
assert.equal(units([commit,commit],[...rows,...rows,{...rows[0],who:4}]),70)
assert.equal(units([{...commit,merge:true}],[]),25)
assert.equal(units([{...commit,at:new Date(now-7*86400000).toISOString()}],[]),25)
report.results['smash-di'].state='blocked'
assert.equal(units([commit],rows),0)
console.log('PASS four Relay members, project and privacy filters, deduplication, expiry and estimate limits')

const ids=['fighter-select','te-access','main-menu','te-friendlies','te-replays','te-training','stage-camera','te-stages','stage-blast-zones',
  'live-subframe','stage-select','stage-collision','rollback-budget','rewind-match','defense-rollback','manual-l-cancel',
  'auto-l-cancel','directional-influence','content-audit','vulkan-output','te-outfits','gesture-fixture','input-buffer']
const style={stages:[{id:'style',checks:ids.map(id=>({id}))}]}
const state={results:Object.fromEntries(ids.map(id=>[id,{state:'active'}]))}
const baseline=Object.fromEntries(ids.map(id=>[id,25]))
function compare(expected,items=[],commits=[],local=[]){
  const signals={},pulls=publicPulls(items)
  const total=estimate(style,state,commits,local,now,signals,pullEvidence(pulls,items))
  assert.deepEqual(signals,{...baseline,...expected})
  assert.equal(total,Object.values(signals).reduce((a,b)=>a+b,0))
  assert.ok(!JSON.stringify(pulls).includes('secret'))
}
const open={pr:true,id:18,head:'a'.repeat(40),title:'Menus and friendlies',user:'contributor',date:commit.at,
  ref:'feature/menus',draft:true,files:['game/presentation/fighter_screen.h','tools/presentation/screen.cpp','private/secret']}
const merged={...open,files:undefined,closed:true,merged:true}
compare({'fighter-select':35},[open,open],[{...commit,sha:open.head,title:'Add friendlies'}])
compare({'fighter-select':40},[open,merged])
compare({'fighter-select':40},[merged,open])
compare({'fighter-select':40},[{...merged,files:open.files,date:'2026-12-01T00:00:00Z'}])
compare({},[open,{...open,closed:true}])
compare({},[{...open,files:['tracker/public/app.js']}])
compare({},[open,{...open,date:new Date(now+1).toISOString(),head:'b'.repeat(40),title:'Menus',files:undefined}])
compare({'te-friendlies':35},[{...open,files:['game/modes/friendlies.h']}])
compare({'te-replays':40},[],[{...commit,title:'Add replay autosave and list'}])
compare({'stage-camera':35},[],[],[{who:3,type:'activity',at:now,topics:['Stage camera']}])
compare({},[],[{...commit,title:'Improve menu art and controls'},{...commit,title:'Tracker for practice controls'}],
  [{who:2,type:'activity',at:now,topics:['Menus & HUD','Stages','Practice']},
   {who:3,type:'commit',at:now-86400000,topics:['Stage camera']}])
console.log('PASS checkpoint-specific PRs, merges, title fallback, private activity and stale file lists')
for(const file of ['host/input_events.h','host/subframe.h','host/early_input_rules.h','tests/netplay/link_matrix.cpp','tests/session/subframe.cpp']){
  compare({'live-subframe':35},[{...open,files:[file]}])
  compare({'live-subframe':40},[{...merged,files:[file]}])
}
for(const title of ['Subframe predictions','Queue sub-frame controller reports','Early input sampling','Provisional pad samples']){
  compare({'live-subframe':40},[],[{...commit,title}])
}
compare({},[{...open,files:['private/host/input_events.h','tests/session/subframe.cpp.old','host/pad_wire.h']}],
  ['Online play','Subframe animation','Docs for subframe rollback','Tracker on early input sampling','Controller reports']
    .map(title=>({...commit,title})),[{who:0,type:'activity',at:now,topics:['Testing','Controllers','Online play']}])
compare({'live-subframe':50},[{...merged,files:['host/input_events.h']}],[],[
  {who:0,type:'commit',at:now,topics:['Subframe predictions']},
  {who:0,type:'snapshot',changed:1,at:now,topics:['Subframe predictions']}])
compare({'stage-select':35},[{...open,files:['game/presentation/stages.h']}])
compare({'stage-collision':35},[{...open,files:['tools/presentation/stages.py']}])
compare({'defense-rollback':35,'rollback-budget':35,'rewind-match':35},[{...open,
  files:['tests/session/defense_rewind.cpp','tests/rollback/profile_replay.py','tests/rollback/input_window.cpp']}])
compare({'fighter-select':40,'te-outfits':40},[],[{...commit,title:'Put settings, tags and outfits on disk and lay out fighter select for two'}])
compare({'rollback-budget':40},[],[{...commit,title:'Separate restore and resimulation timings with repeatable input probes'}])
compare({'auto-l-cancel':40,'manual-l-cancel':40},[],[{...commit,title:'Default to automatic landings and synchronize opt-in manual L-cancel feedback per player'}])
console.log('PASS scoped subframe, timing, combat and presentation checkpoint attribution')

// The T26 match checks start pending. Only a live, named topic or a
// current implementation file may start their estimated share.
const gates=['legal-stages','platform-regression']
function gateSignals(items=[],topics=[],commits=[],state='pending'){
  const plan={stages:[{checks:gates.map(id=>({id,kind:'match'}))}]}
  const results=Object.fromEntries(gates.map(id=>[id,{state}]))
  const signals={}
  const local=[{who:3,type:'snapshot',changed:1,at:now,topics}]
  estimate(plan,{results},commits,local,now,signals,pullEvidence(publicPulls(items),items))
  return signals
}
const namedGates=['Legal stages','Platform regression']
const targeted={...open,files:['tests/modes/legal_stages.cpp','tests/release/test_platform_regression.py']}
const general={...open,title:'Legal stages and platform regression',files:[
  'tests/modes/run.py','tests/modes/stage_restore.cpp','tests/release/audit.py',
  'tools/presentation/stages.py','game/presentation/stages.h','docs/modes/legal_stages.md',
  'private/tests/modes/legal_stages.cpp','tests/modes/platform_regression.py.old'
]}
assert.deepEqual(gateSignals([general],['Platform','Regression','Stage geometry','Stage select','Levels','Testing']),{})
assert.deepEqual(gateSignals([],[...namedGates]),{'legal-stages':10,'platform-regression':10})
assert.deepEqual(gateSignals([],[],[{...commit,title:general.title}]),{})
assert.deepEqual(gateSignals([{...general,files:undefined}]),{})
assert.deepEqual(gateSignals([targeted],namedGates),{'legal-stages':15,'platform-regression':15})
assert.deepEqual(gateSignals([{...targeted,merged:true}]),{'legal-stages':20,'platform-regression':20})
assert.deepEqual(gateSignals([{...targeted,implemented:[targeted.files[0]]}]),{'legal-stages':15})
assert.deepEqual(gateSignals([{...targeted,implemented:[]}]),{})
assert.deepEqual(gateSignals([{...targeted,closed:true}]),{})
// GitHub supplies updated_at/head.sha/base.ref. Relay alone supplies the diff.
const raw={...targeted,base:'main',baseSha:'c'.repeat(40),implemented:[targeted.files[0]]}
const live={...targeted,base:'main',date:new Date(raw.date).toISOString(),files:undefined}
for(const pair of [[raw,live],[live,raw],[raw]]){
  assert.deepEqual(gateSignals(pair),{'legal-stages':15})
  assert.deepEqual(gateSignals([{...live,merged:true,closed:true},...pair]),{'legal-stages':20})
}
for(const mismatch of [{base:'other'},{base:undefined},{head:undefined},{closed:true},
                      {date:new Date(Date.parse(live.date)-1000).toISOString()},
                      {implemented:['tests/modes/not-in-this-diff.cpp']}]){
  assert.deepEqual(pullEvidence(publicPulls([live]),[{...raw,...mismatch}])[0].files?.length||0,0)
}
assert.deepEqual(gateSignals([live,{...raw,base:'other'}]),{})
assert.deepEqual(gateSignals([live,{...raw,head:undefined}]),{})
assert.deepEqual(gateSignals([live,{...raw,implemented:undefined},{...raw,implemented:[]}]),{})
for(const state of ['blocked','failed','pass'])assert.deepEqual(gateSignals([targeted],namedGates,[],state),{})
console.log('PASS T26 targeted test files and topics, no credit for generic work or titles on pending matches')

const routes=[
  ['tests/rollback/pad_responses.cpp','Player input responses','match-input'],
  ['tests/netplay/rematch_timing.cpp','Rematch timing','disconnect-recovery'],
  ['tests/driver/probe_match.py','Independent match replays','repeat-match'],
  ['tests/rollback/correction_cost.cpp','Rollback cost','rollback-budget'],
  ['tests/rollback/checkpoint_pair.py','Peer correction trial','live-rollback'],
  ['tests/netplay/late_hints.cpp','Early input sampling','live-subframe']
]
const batch={stages:[{checks:routes.map(([, ,id])=>({id}))}]}
for(const [file,topic,id] of routes){
  const collect=(files,topics)=>{
    const signals={}
    const local=localRows([null,{time:now,data:[{p:1,topics,changed:0,ahead:null,outside:1}]}],[],now)
    estimate(batch,{results:{}},[],local,now,signals,files.length?[{head:'c'.repeat(40),files}]:[])
    return signals
  }
  const last=Array(19).fill('Testing').concat(topic)
  assert.deepEqual(collect([],last),{[id]:10})
  assert.deepEqual(collect([file],[]),{[id]:15})
  assert.deepEqual(collect([file],last),{[id]:15})
  assert.deepEqual(collect(['private/'+file,file+'.bak'],['Testing','Online play']),{})
}
console.log('PASS extended Relay batches and public diagnostic files refer to the same checkpoints')
