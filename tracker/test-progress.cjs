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
let outage=false,missingReport=false
global.fetch=async url=>{
  const u=new URL(url)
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
  if(u.hostname==='relay-duo.pages.dev'&&!outage)return Response.json({data:relayData,stale})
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
  assert.deepEqual(live.heads,{main:sha(1),hero:sha(2)})
  assert.ok(live.reportOnline&&live.mainOnline&&live.feedOnline&&live.branchOnline&&live.prOnline)
  assert.equal(live.pulls[0].head,sha(3))
  const updated=new Date(Date.parse(date)+1000).toISOString()
  repair={...report,updated}
  const history=[1,2,6,7].map(n=>({id:sha(n),date,title:'Update'}))
  const progress={course:report.course,checkedMain:sha(6),checkedHead:sha(7)}
  relayData={items:[],commits:history,mainHead:sha(6),workingHead:sha(7),progress}
  reads=[]
  const ahead=await refresh()
  assert.deepEqual(ahead.heads,{main:sha(6),hero:sha(2)})
  assert.equal(ahead.report.updated,updated)
  assert.equal(ahead.reportOnline,false) // Hero ancestry lost during dedup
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
  outage=true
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
  commits.main=null
  const down=await refresh()
  assert.ok(!down.mainOnline&&down.branchOnline)
  assert.equal(down.heads.main,null)
  console.log('PASS full endpoint, branch updates, corrupt report fallback, PR merge during Relay outage')
})().catch(e=>{console.error(e.message);process.exitCode=1})
