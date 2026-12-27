import {publicPulls,relaySummary} from '../../public/pulls.mjs'
import {score,fingerprint} from '../../public/rules.mjs'
import {compact,evaluate} from '../../live-team.mjs'
import {timelineCommits} from '../../branch-activity.mjs'
import {readBuild} from '../../public/build-status.mjs'
// Fixed upstreams. No local record, member identity or unpublished branch leaves this endpoint.
import {snapshots} from './team.js'
import course from '../../public/course.json'
import snapshot from '../../public/verified.json'
const repo='seiiimy/smash4-legacy'
async function read(url) {
  const r=await fetch(url,{headers:{'User-Agent':'legacy-course','Accept':'application/json'},cf:{cacheEverything:true,cacheTtl:url.startsWith('https://relay-duo.pages.dev/')?15:60},signal:AbortSignal.timeout(8000)})
  if(!r.ok)return null
  const text=await r.text()
  if(text.length>(url.startsWith('https://relay-duo.pages.dev/')?2000000:500000))return null
  return JSON.parse(text)
}
async function branch(name){
  const raw=await read('https://api.github.com/repos/'+repo+'/commits?per_page=60&sha='+encodeURIComponent(name)).catch(()=>null)
  const commits=Array.isArray(raw)?raw.filter(c=>/^[a-f0-9]{40}$/.test(c?.sha)).map(c=>({
    sha:c.sha,at:c.commit.committer.date,title:c.commit.message.split('\n')[0].slice(0,145),branch:name,author:c.author?.login||'Contributor',merge:c.parents?.length>1
  })):[]
  const result=await read('https://raw.githubusercontent.com/'+repo+'/'+(commits[0]?.sha || 'refs/heads/'+name)+'/tracker/public/verified.json').catch(()=>null)
  return {commits,result}
}
export async function onRequestGet({env}){
  const [hero,main,relay,rows,buildStatus,livePulls]=await Promise.all([branch('hero/full-build'),branch('main'),
    read('https://relay-duo.pages.dev/feed?p=1').catch(()=>null),snapshots(env).catch(()=>null),readBuild(env.STATUS),
    read('https://api.github.com/repos/'+repo+'/pulls?state=all&sort=updated&per_page=50').catch(()=>null)])
  const prs=Array.isArray(livePulls)?livePulls.map(p=>({
    pr:true,id:p.number,date:p.updated_at,created:p.created_at,mergedAt:p.merged_at,merged:!!p.merged_at,
    title:p.title,user:p.user?.login,head:p.head?.sha,ref:p.head?.ref,base:p.base?.ref,draft:p.draft,closed:p.state==='closed'
  })):[]
  const items=Array.isArray(relay?.data?.items)?relay.data.items:[]
  const pulls=publicPulls([...prs,...items])
  const fromRelay=(relay?.data?.commits||[]).filter(c=>/^[a-f0-9]{40}$/.test(c.id)).map(c=>({
    sha:c.id,at:c.date,title:String(c.title).slice(0,145),author:c.user,branch:c.branch==='hero/full-build'?c.branch:'main',merge:!!c.merge
  }))
  const integrated=[...new Map([...hero.commits,...main.commits,...fromRelay].map(c=>[c.sha,c])).values()].sort((a,b)=>Date.parse(b.at)-Date.parse(a.at))
  const digest=await fingerprint(course)
  let board,report
  for(const candidate of [snapshot,hero.result,main.result].filter(r=>r?.course===snapshot.course&&r?.results).sort((a,b)=>Date.parse(b.updated)-Date.parse(a.updated))){
    try{board=score(course,candidate,digest);report=candidate;break}catch{}
  }
  if(!board)return Response.json({error:'No valid test report'},{status:503})
  const totals=evaluate(compact(board,report.seimyOriginalPercent),integrated,items,rows,Date.now(),pulls)
  const commits=timelineCommits(integrated,pulls,items,relay?.data?.pullCommits)
  return Response.json({buildStatus,pulls,relayActivity:relaySummary(rows),report,commits,...totals,relay:rows!==null,branchOnline:hero.commits.length>0,feedOnline:!!relay?.data&&!relay.stale,prOnline:Array.isArray(livePulls)||!!relay?.data&&!relay.stale},{
    headers:{'Cache-Control':'no-store','X-Content-Type-Options':'nosniff'}
  })
}
