import {publicPulls,relaySummary} from '../../public/pulls.mjs'
import {score,fingerprint,gloryRelease} from '../../public/rules.mjs'
import {compact,evaluate} from '../../live-team.mjs'
import {timelineCommits} from '../../branch-activity.mjs'
import {readBuild} from '../../public/build-status.mjs'
// Fixed upstreams. No local record, member identity or unpublished branch leaves this endpoint.
import {snapshots} from './team.js'
import course from '../../public/course.json'
import snapshot from '../../public/verified.json'
import {read,pullsURL,repo} from '../../upstream.mjs'
async function branch(name){
  const raw=await read('https://api.github.com/repos/'+repo+'/commits?per_page=60&sha='+encodeURIComponent(name)).catch(()=>null)
  const commits=Array.isArray(raw)?raw.filter(c=>/^[a-f0-9]{40}$/.test(c?.sha)&&
    typeof c.commit?.message==='string'&&Number.isFinite(Date.parse(c.commit.committer?.date))).map(c=>({
    sha:c.sha,at:c.commit.committer.date,title:c.commit.message.split('\n')[0].slice(0,145),branch:name,author:c.author?.login||'Contributor',merge:c.parents?.length>1
  })):[]
  const result=await read('https://raw.githubusercontent.com/'+repo+'/'+(commits[0]?.sha || 'refs/heads/'+name)+'/tracker/public/verified.json').catch(()=>null)
  return {commits,result}
}
export async function onRequestGet({env}){
  const [hero,main,relay,rows,buildStatus,livePulls,glory]=await Promise.all([branch('hero/full-build'),branch('main'),
    read('https://relay-duo.pages.dev/feed?p=1').catch(()=>null),snapshots(env).catch(()=>null),readBuild(env.STATUS),
    read(pullsURL).catch(()=>null),
    read('https://4glory.gg/v1/releases').then(gloryRelease).catch(()=>null)])
  const prs=Array.isArray(livePulls)?livePulls.filter(p=>p?.number).map(p=>({
    pr:true,id:p.number,date:p.updated_at,created:p.created_at,mergedAt:p.merged_at,merged:!!p.merged_at,
    title:p.title,user:p.user?.login,head:p.head?.sha,ref:p.head?.ref,base:p.base?.ref,draft:p.draft,closed:p.state==='closed'
  })):[]
  const items=Array.isArray(relay?.data?.items)?relay.data.items:[]
  const pulls=publicPulls([...prs,...items])
  const fromRelay=(Array.isArray(relay?.data?.commits)?relay.data.commits:[]).filter(c=>/^[a-f0-9]{40}$/.test(c?.id)&&Number.isFinite(Date.parse(c.date))).map(c=>({
    sha:c.id,at:c.date,title:String(c.title).slice(0,145),author:c.user,branch:c.branch==='hero/full-build'?c.branch:'main',merge:!!c.merge
  }))
  const integrated=[...new Map([...hero.commits,...main.commits,...fromRelay].map(c=>[c.sha,c])).values()].sort((a,b)=>Date.parse(b.at)-Date.parse(a.at))
  const digest=await fingerprint(course)
  let board,report,validReports=0
  for(const candidate of [hero.result,main.result,snapshot].filter(r=>r?.course===snapshot.course&&r?.results).sort((a,b)=>Date.parse(b.updated)-Date.parse(a.updated))){
    if(candidate===snapshot&&board)continue
    try{
      const evaluated=score(course,candidate,digest)
      if(candidate!==snapshot)validReports++
      if(!board){board=evaluated;report=candidate}
    }catch{}
  }
  if(!board)return Response.json({error:'No valid test report'},{status:503})
  const totals=evaluate(compact(board,report.seimyOriginalPercent),integrated,items,rows,Date.now(),pulls)
  const commits=timelineCommits(integrated,pulls,items,relay?.data?.pullCommits)
  const feedOnline=!!relay?.data&&!relay.stale
  const heads={main:main.commits[0]?.sha||null,hero:hero.commits[0]?.sha||null}
  const reportOnline=validReports===2
  return Response.json({glory,buildStatus,pulls,relayActivity:relaySummary(rows),report,commits,...totals,
    checkedAt:Date.now(),heads,reportOnline,mainOnline:!!heads.main,
    relay:rows!==null,branchOnline:!!heads.hero,feedOnline,prOnline:Array.isArray(livePulls)||feedOnline},{
    headers:{'Cache-Control':'no-store','X-Content-Type-Options':'nosniff'}
  })
}
