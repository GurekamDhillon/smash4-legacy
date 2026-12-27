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

const ids=['fighter-select','te-access','main-menu','te-friendlies','te-replays','te-training','stage-camera','te-stages','stage-blast-zones']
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
