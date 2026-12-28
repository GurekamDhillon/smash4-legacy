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
    return Response.json([{sha,commit:{message:'Peer timing',committer:{date}}}])
  }
  if(u.hostname==='raw.githubusercontent.com'){
    if(missingReport&&u.pathname.includes(sha(2)))return Response.json({...report,events:null})
    return Response.json(report)
  }
  if(u.hostname==='relay-duo.pages.dev'&&!outage)return Response.json({data:{items:[],commits:[]},stale:false})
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
