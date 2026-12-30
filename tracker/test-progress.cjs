// Test the actual Pages handler, bundled in memory. All upstream data is synthetic.
const {buildSync}=require('esbuild')
const {strict:assert}=require('node:assert')
const source=buildSync({entryPoints:['functions/api/progress.js'],bundle:true,format:'esm',write:false}).outputFiles[0]
const report=require('./public/verified.json')
const sha=n=>String(n).repeat(40)
const commits={main:sha(1),'hero/full-build':sha(2)}
const date=report.updated
const pr={number:55,updated_at:date,created_at:date,user:{login:'GurekamDhillon'},
  title:'Menu updates',head:{sha:sha(3),ref:'peace/update'},base:{ref:'main'},state:'open'}
const env={STATUS:{get:async()=>null}}
let relayData={items:[],commits:[]},stale=false,repair,reads=[],previous=report
let outage=false,missingReport=false,retry=null,retries=0
let archive=null,archiveReads=0
let checks=0,checked=null
global.fetch=async url=>{
  const u=new URL(url)
  if(u.hostname==='relay-duo.pages.dev'&&u.pathname==='/data.json'){
    archiveReads++
    return archive?Response.json(archive):new Response(null,{status:503})
  }
  if(u.pathname.endsWith('/pulls')){
    assert.equal(u.searchParams.get('direction'),'desc')
    return Response.json([pr])
  }
  if(u.pathname.endsWith('/commits')){
    const sha=commits[u.searchParams.get('sha')]
    if(!sha)return new Response(null,{status:503})
    return Response.json((sha===commits['hero/full-build']&&sha==='6'.repeat(40)?[sha,'2'.repeat(40)]:[sha]).map(sha=>({sha,commit:{message:'Peer timing',committer:{date}}})))
  }
  if(u.hostname==='raw.githubusercontent.com'){
    reads.push(u.pathname)
    if(u.pathname.includes(sha(6)))return Response.json(repair)
    if(missingReport&&u.pathname.includes(sha(2)))return Response.json({...report,events:null})
    return Response.json(previous)
  }
  if(u.hostname==='relay-duo.pages.dev'&&u.searchParams.get('retry')==='1'){
    retries++
    if(u.searchParams.has('check'))throw Error('retry forced a refresh')
    return retry?Response.json(retry):new Response(null,{status:503})
  }
  if(u.hostname==='relay-duo.pages.dev'&&!outage){
    if(u.searchParams.get('check')==='1'){
      checks++
      return checked?Response.json(checked):new Response(null,{status:503})
    }
    return Response.json({data:relayData,stale})
  }
  return new Response(null,{status:503})
}
;(async()=>{
  const {onRequestGet}=await import('data:text/javascript;base64,'+Buffer.from(source.contents).toString('base64'))
  const refresh=async()=>{
    const response=await onRequestGet({env})
    assert.equal(response.status,200)
    assert.equal(response.headers.get('Cache-Control'),'no-store')
    return response.json()
  }
  const live=await refresh()
  assert.equal(live.scoreModel,(await import('./public/refresh.mjs')).scoreModel)
  assert.deepEqual(live.heads,{main:sha(1),hero:sha(2)})
  assert.ok(live.reportOnline&&live.mainOnline&&live.feedOnline&&live.branchOnline&&live.prOnline)
  assert.equal(live.pulls[0].head,sha(3))
  const {groups,later,passed}=live.workPlan
  const all=[...Object.values(groups),...Object.values(later.Hero),...Object.values(later.Seimy),passed].flat()
  assert.equal(live.workPlan.updated,live.report.updated)
  assert.equal(all.length,new Set(all).size)
  assert.deepEqual(all.sort(),require('./public/course.json').stages.flatMap(s=>s.checks.map(c=>c.id)).sort())
  assert(!all.includes('private'))
  const updated=new Date(Date.parse(date)+1000).toISOString()
  repair={...report,updated}
  // Full signed synthetic course and a long journal, all in memory.
  {
    const {complete}=await import('./test-rules.mjs')
    const events=Array.from({length:740},(_,i)=>({at:date,id:'handoff-merge',
      name:'Offline test '+i,note:'x'.repeat(730)}))
    previous={...complete,updated,events,seimyOriginalPercent:44}
    assert.ok(JSON.stringify(previous).length>550000)
    const signed=await refresh()
    assert.ok(signed.reportOnline)
    assert.equal(signed.report.events.length,740)
    assert.equal(signed.percent,100)
    assert.equal(signed.workPlan.passed.length,all.length)
    assert.equal(Object.values(signed.workPlan.groups).flat().length,0)
    assert.deepEqual(signed.people.map(p=>p.points),[36,36,13,15])
    const {['release-approval']:removed,...unsigned}=complete.results
    assert.ok(removed)
    previous={...previous,results:unsigned}
    const pending=await refresh()
    assert.ok(pending.reportOnline&&pending.percent<100)
    assert.deepEqual(pending.workPlan.later.Hero.approval,['release-approval'])
    previous=report
    console.log('PASS large journal reaches 100 in Pages only with complete signed evidence')
  }
  const history=[1,2,6,7].map(n=>({id:sha(n),date,title:'Update'}))
  const progress={course:report.course,checkedMain:sha(6),checkedHead:sha(7)}
  relayData={items:[],commits:history,mainHead:sha(6),workingHead:sha(7),progress}
  reads=[]
  const ahead=await refresh()
  assert.deepEqual(ahead.heads,{main:sha(6),hero:sha(2)})
  assert.equal(ahead.report.updated,updated)
  assert.equal(ahead.reportOnline,false) // Hero ancestry lost during dedup
  assert.equal(ahead.workPlan,null)
  assert.equal(reads.length,3)
  relayData.workingHead=progress.checkedHead=sha(6)
  reads=[]
  const shared=await refresh()
  assert.deepEqual(shared.heads,{main:sha(6),hero:sha(6)})
  assert.ok(shared.reportOnline)
  assert.equal(reads.length,3)
  repair={...report,updated:date}
  const priorDate=new Date(Date.parse(date)+2000).toISOString()
  previous={...report,updated:priorDate}
  assert.equal((await refresh()).report.updated,priorDate)
  previous=report
  repair={...repair,events:null}
  const damaged=await refresh()
  assert.equal(damaged.reportOnline,false)
  assert.equal(damaged.workPlan,null)
  assert.equal(damaged.report.updated,date)
  repair={...report,updated}
  for(const delta of [{stale:true},{commits:history.slice(2)},{progress:{...progress,course:'foreign'}},
                      {progress:{...progress,checkedMain:sha(8)}}]){
    const original=relayData
    relayData={...relayData,...delta}
    stale=!!delta.stale
    reads=[]
    const rejected=await refresh()
    assert.equal(reads.length,2)
    assert.equal(rejected.report.updated,date)
    assert.deepEqual(rejected.heads,live.heads)
    relayData=original
  }
  // An unmerged Hero-only history retains branch labels. A newer GitHub
  // list containing Relay's head must win even with the same commit dates.
  relayData.mainHead=progress.checkedMain=sha(1)
  relayData.commits=history.map(c=>c.id===sha(1)?c:{...c,branch:'hero/full-build'})
  reads=[]
  const working=await refresh()
  assert.deepEqual(working.heads,{main:sha(1),hero:sha(6)})
  assert.ok(working.reportOnline)
  assert.equal(reads.length,3)
  relayData.workingHead=progress.checkedHead=sha(2)
  commits['hero/full-build']=sha(6)
  reads=[]
  assert.equal((await refresh()).heads.hero,sha(6))
  assert.equal(reads.length,2)
  commits['hero/full-build']=sha(2)
  console.log('PASS proven Relay ancestry, shared SHA, ambiguous branch, stale, invalid and divergent histories')
  const old={pr:true,id:pr.number,user:pr.user.login,title:pr.title,head:pr.head.sha,ref:pr.head.ref,
    base:pr.base.ref,date,files:['tests/presentation/stages.py'],implemented:['tests/presentation/stages.py']}
  const fresh={...old,date:updated}
  relayData={...relayData,items:[old],time:Date.now()-60000}
  const expected=await refresh()
  assert.equal(checks,0)
  pr.updated_at=updated
  const newer={...relayData,time:Date.now(),items:[fresh]}
  checked={data:newer,stale:false}
  const repaired=await refresh()
  assert.equal(checks,1)
  assert.deepEqual(repaired.signals,expected.signals)
  assert.deepEqual(repaired.heads,expected.heads)
  const held=relayData
  relayData={...held,time:Date.now()}
  const throttled=await refresh()
  assert.equal(checks,1)
  assert.notDeepEqual(throttled.signals,expected.signals)
  for(const delta of [{progress:null},{time:null},{items:[{...old,files:[]}]},
                      {items:[{...old,head:sha(9)}]},{items:[{...old,base:'other'}]}]){
    relayData={...held,...delta}
    await refresh()
    assert.equal(checks,1)
  }
  relayData=held
  for(const bad of [null,{data:newer,stale:true},...[{time:held.time-1},{time:held.time},
     {items:[old]},{items:[{...fresh,head:sha(9)}]},{items:[{...fresh,base:'other'}]},
     {workingHead:sha(9)},{progress:{...progress,checkedMain:sha(9)}}].map(delta=>({data:{...newer,...delta},stale:false}))]){
    checked=bad
    const before=checks
    const rejected=await refresh()
    assert.equal(checks,before+1)
    assert.deepEqual(rejected.signals,throttled.signals)
    assert.deepEqual(rejected.heads,expected.heads)
  }
  pr.updated_at=date
  console.log('PASS bounded Relay PR evidence refresh, throttle, failed, stale, older and mismatched retries')
  assert.equal(archiveReads,0)
  assert.equal(retries,0)
  const beforeRetry=await refresh()
  const good={...relayData,schema:3,time:Date.now(),mainHead:sha(1),workingHead:sha(2),
    progress:{...progress,checkedMain:sha(1),checkedHead:sha(2)}}
  outage=true
  retry={data:good,stale:false}
  const recovered=await refresh()
  assert.equal(retries,1)
  assert.equal(archiveReads,0)
  assert.ok(recovered.feedOnline&&recovered.feedRecovered)
  assert.deepEqual(recovered.signals,beforeRetry.signals)
  assert.deepEqual(recovered.people,beforeRetry.people)
  assert.deepEqual(recovered.heads,beforeRetry.heads)
  assert.ok(!recovered.pulls[0].files)
  const badRetries=[{data:good,stale:true},...[{schema:2},{time:Date.now()-421000},{time:Date.now()+60000},
      {commits:[]},{items:null},{progress:{...good.progress,course:'foreign'}},
      {progress:{...good.progress,checkedMain:sha(6)}},{workingHead:sha(9)}
    ].map(delta=>({stale:false,data:{...good,...delta}}))]
  for(const bad of badRetries){
    retry=bad
    const partial=await refresh()
    assert.ok(!partial.feedRecovered&&!partial.feedOnline)
    assert.notDeepEqual(partial.signals,beforeRetry.signals)
  }
  assert.equal(retries,1+badRetries.length)
  assert.equal(archiveReads,badRetries.length)
  archiveReads=0
  retry=null
  console.log('PASS transient Relay read recovery, same evidence, stale or inconsistent replacement rejected')
  missingReport=true
  commits.main=sha(4)
  pr.head.sha=sha(5)
  pr.merged_at=date
  const changed=await refresh()
  assert.ok(!changed.feedOnline&&!changed.reportOnline&&changed.prOnline)
  assert.equal(changed.heads.main,sha(4))
  assert.ok(changed.pulls[0].merged)
  assert.equal(changed.pulls[0].head,sha(5))
  assert.equal(changed.report.updated,date)
  assert.equal(changed.percent,live.percent)
  assert.equal(archiveReads,1)
  const then=new Date(Date.now()-10000).toISOString()
  const merged={...old,id:22,created:then,date:then,mergedAt:then,merged:true,closed:true,
    mergeId:sha(7),body:'private',areas:['tracker'],title:'Merged work'}
  const backup={schema:3,time:Date.now(),mainHead:sha(4),progress:{course:report.course,live:100},
    commits:[{id:sha(4)},{id:sha(7)},{id:sha(8),branch:'hero/full-build'}],
    items:[merged,{...merged,id:pr.number},{...merged,id:23,merged:false,closed:false},
      {...merged,id:24,base:'other'},{...merged,id:25,mergeId:sha(8)},
      {...merged,id:26,mergeId:sha(9)},{...merged,id:27,mergedAt:null}]}
  archive=[{},backup]
  const saved=await refresh()
  assert.equal(archiveReads,2)
  assert.equal(saved.pulls.length,2)
  assert.deepEqual(saved.pulls.find(p=>p.id===pr.number),changed.pulls[0])
  const extra=saved.pulls.find(p=>p.id===22)
  assert.ok(extra.merged&&!extra.files&&!extra.body&&!extra.areas&&!extra.implemented)
  for(const k of ['feedOnline','prOnline','signals','people','percent','commits','heads','report'])
    assert.deepEqual(saved[k],changed[k])
  for(const delta of [{schema:2},{time:Date.now()+60000},{mainHead:sha(7)},
      {progress:{course:'foreign'}},{items:{}},{commits:[{id:sha(7)}]}]){
    archive=[{}, {...backup,...delta}]
    const before=archiveReads
    assert.deepEqual((await refresh()).pulls,changed.pulls)
    assert.equal(archiveReads,before+1)
  }
  archive=[{},backup]
  commits.main=null
  const down=await refresh()
  assert.ok(!down.mainOnline&&down.branchOnline)
  assert.equal(down.heads.main,null)
  assert.deepEqual(down.pulls,changed.pulls)
  console.log('PASS bounded historical merge recovery, live precedence and score isolation')
  console.log('PASS full endpoint, branch updates, corrupt report fallback, PR merge during Relay outage')
})().catch(e=>{console.error(e.message);process.exitCode=1})
