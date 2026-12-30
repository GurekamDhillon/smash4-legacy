import {publicPulls,relaySummary} from '../../public/pulls.mjs'
import {score,fingerprint,gloryRelease} from '../../public/rules.mjs'
import {teamScore} from '../../public/team-score.mjs'
import {finishPlan} from '../../public/finish.mjs'
import {compact,evaluate} from '../../live-team.mjs'
import {timelineCommits} from '../../branch-activity.mjs'
import {readBuild} from '../../public/build-status.mjs'
import {scoreModel} from '../../public/refresh.mjs'
// Fixed upstreams. No local record, member identity or unpublished branch leaves this endpoint.
import {snapshots} from './team.js'
import course from '../../public/course.json'
import snapshot from '../../public/verified.json'
import {read,pullsURL,repo} from '../../upstream.mjs'
const feedURL='https://relay-duo.pages.dev/feed?p=1'
// GitHub returns the last 50 updates. During a feed outage, restore only
// missing historical merges from the public deployment. No archive inputs
// are used for scoring, live status, branch history or open PRs.
async function archivedMerges(main,prs){
  if(!main.commits.length)return []
  const data=await read('https://relay-duo.pages.dev/data.json',fetch,1800).catch(()=>null)
  const history=Array.isArray(data)&&data.length===2&&data[1]
  if(history?.schema!==3||history.progress?.course!==snapshot.course||
     !Number.isSafeInteger(history.time)||history.time>Date.now()+5000||
     !main.commits.some(c=>c.sha===history.mainHead)||
     !Array.isArray(history.commits)||!Array.isArray(history.items))return []
  const merged=new Set(history.commits.filter(c=>c&&!c.branch&&typeof c.id==='string'&&
    /^[a-f0-9]{40}$/.test(c.id)).map(c=>c.id))
  if(!merged.has(history.mainHead))return []
  const known=new Set(prs.map(p=>p.id)) // include closed and reopened PRs
  return history.items.filter(p=>p?.pr===true&&p.merged===true&&p.closed===true&&p.base==='main'&&
    !known.has(p.id)&&merged.has(p.mergeId)&&typeof p.head==='string'&&/^[a-f0-9]{40}$/.test(p.head)&&
    typeof p.created==='string'&&typeof p.mergedAt==='string'&&typeof p.date==='string'&&
    Date.parse(p.created)<=Date.parse(p.mergedAt)&&Date.parse(p.mergedAt)<=Date.parse(p.date)&&
    Date.parse(p.date)<=history.time).map(({id,user,title,created,date,mergedAt,head,ref,base})=>
      ({id,user,title,created,date,mergedAt,head,ref,base,pr:true,merged:true,closed:true}))
}
// A comment can advance updated_at without moving a ref. Relay won't
// notice until its seven-minute sync, and pullEvidence requires an exact
// date. Retry once outside Relay's 22s throttle, only for lost file evidence.
async function scoringItems(relay,items,prs){
  const old=relay?.data
  if(relay?.stale!==false||!Number.isSafeInteger(old?.time)||Date.now()-old.time<22000||
     !old.mainHead||!old.workingHead||old.progress?.course!==snapshot.course||
     old.progress.checkedMain!==old.mainHead||old.progress.checkedHead!==old.workingHead)return items
  const live=new Map(publicPulls(prs).map(p=>[p.id,p]))
  const behind=items.filter(r=>{
    const p=live.get(r?.id)
    return p?.head&&r.pr===true&&(!r.closed||r.merged)&&r.head===p.head&&r.base===p.base&&
      Array.isArray(r.files)&&r.files.length&&Date.parse(r.date)<Date.parse(p.date)
  })
  if(!behind.length)return items
  const refresh=await read(feedURL+'&check=1').catch(()=>null)
  const next=refresh?.data
  if(refresh?.stale!==false||!Number.isSafeInteger(next?.time)||next.time<=old.time||
     !Array.isArray(next.items)||next.mainHead!==old.mainHead||next.workingHead!==old.workingHead||
     next.progress?.course!==snapshot.course||next.progress.checkedMain!==next.mainHead||
     next.progress.checkedHead!==next.workingHead)return items
  // Keep the original timeline, branch proofs and unrelated PRs intact.
  // Only an exact match for the GitHub revision can supply new evidence.
  const replacements=new Map()
  for(const r of behind){
    const p=live.get(r.id)
    const match=next.items.find(n=>n?.pr===true&&n.id===p.id&&n.head===p.head&&n.base===p.base&&
      Date.parse(n.date)===Date.parse(p.date)&&!!n.merged===p.merged&&(!n.closed||n.merged)&&
      Array.isArray(n.files)&&n.files.length)
    if(match)replacements.set(r,match)
  }
  return items.map(r=>replacements.get(r)||r)
}
// Relay lists all main ancestors and marks only Hero commits absent from
// main. A previously merged Hero head has ambiguous ancestry. Never infer
// its successor from arrival order, commit dates or PR title.
function advance(name,commits,relay){
  const data=relay?.data, progress=data?.progress
  if(relay?.stale!==false||progress?.course!==snapshot.course||!commits.length||
     !Array.isArray(data.commits)||progress.checkedMain!==data.mainHead||
     progress.checkedHead!==data.workingHead)return null
  const main=name==='main'||data.mainHead===data.workingHead
  const sha=main?data.mainHead:data.workingHead
  if(typeof sha!=='string'||!/^[a-f0-9]{40}$/.test(sha)||commits.some(c=>c.sha===sha))return null
  const seen=id=>data.commits.some(c=>c?.id===id&&(main?!c.branch:c.branch===name))
  if(!seen(sha))return false
  return seen(commits[0].sha)?sha:false
}
async function branch(name,feed,load){
  const raw=await read('https://api.github.com/repos/'+repo+'/commits?per_page=60&sha='+encodeURIComponent(name)).catch(()=>null)
  const commits=Array.isArray(raw)?raw.filter(c=>/^[a-f0-9]{40}$/.test(c?.sha)&&
    typeof c.commit?.message==='string'&&Number.isFinite(Date.parse(c.commit.committer?.date))).map(c=>({
    sha:c.sha,at:c.commit.committer.date,title:c.commit.message.split('\n')[0].slice(0,145),branch:name,author:c.author?.login||'Contributor',merge:c.parents?.length>1
  })):[]
  // Start both raw reads within the existing two parallel 8s stages.
  const head=commits[0]?.sha
  const original=load(head||'refs/heads/'+name)
  const newer=advance(name,commits,await feed)
  const result=newer?await load(newer):null
  return {commits,head:newer||head||null,result:await original,newer,resultAtHead:result}
}
// Losing Relay also loses file-level evidence that GitHub's PR titles
// cannot reconstruct. Try one ordinary read on a different cache key only
// when the primary feed is unavailable. Never force a sync or score the
// archive. Leave eight seconds for branch validation in the 18s UI budget.
async function loadFeed(){
  const deadline=Date.now()+9000
  const original=await read(feedURL).catch(()=>null)
  if(Array.isArray(original?.data?.items))return original
  const remaining=Math.min(3000,deadline-Date.now())
  if(remaining<250)return null
  const retry=await read(feedURL+'&retry=1',fetch,remaining).catch(()=>null)
  const d=retry?.data
  if(retry?.stale!==false||d?.schema!==3||!Array.isArray(d.items)||!Array.isArray(d.commits)||
     !Number.isSafeInteger(d.time)||d.time>Date.now()+5000||Date.now()-d.time>420000||
     d.progress?.course!==snapshot.course||d.progress.checkedMain!==d.mainHead||
     d.progress.checkedHead!==d.workingHead||
     ![d.mainHead,d.workingHead].every(sha=>typeof sha==='string'&&/^[0-9a-f]{40}$/.test(sha)&&
        d.commits.some(c=>c?.id===sha)))return null
  return {data:d,stale:false,recovered:true}
}
export async function onRequestGet({env}){
  const feed=loadFeed()
  const reports=new Map()
  function load(ref){
    if(!reports.has(ref))reports.set(ref,read('https://raw.githubusercontent.com/'+repo+'/'+ref+'/tracker/public/verified.json').catch(()=>null))
    return reports.get(ref)
  }
  const [hero,main,relay,rows,buildStatus,livePulls,glory]=await Promise.all([
    branch('hero/full-build',feed,load),branch('main',feed,load),feed,
    snapshots(env).catch(()=>null),readBuild(env.STATUS),read(pullsURL).catch(()=>null),
    read('https://4glory.gg/v1/releases').then(gloryRelease).catch(()=>null)])
  const prs=Array.isArray(livePulls)?livePulls.filter(p=>p?.number).map(p=>({
    pr:true,id:p.number,date:p.updated_at,created:p.created_at,mergedAt:p.merged_at,merged:!!p.merged_at,
    title:p.title,user:p.user?.login,head:p.head?.sha,ref:p.head?.ref,base:p.base?.ref,draft:p.draft,closed:p.state==='closed'
  })):[]
  const hasItems=Array.isArray(relay?.data?.items)
  const items=hasItems?relay.data.items:[]
  const history=hasItems?[]:archivedMerges(main,prs)
  // A recovered response already spent the one extra Relay request.
  const evidence=relay?.recovered?items:scoringItems(relay,items,prs)
  const pulls=publicPulls([...prs,...items])
  const fromRelay=(Array.isArray(relay?.data?.commits)?relay.data.commits:[]).filter(c=>/^[a-f0-9]{40}$/.test(c?.id)&&Number.isFinite(Date.parse(c.date))).map(c=>({
    sha:c.id,at:c.date,title:String(c.title).slice(0,145),author:c.user,branch:c.branch==='hero/full-build'?c.branch:'main',merge:!!c.merge
  }))
  const integrated=[...new Map([...hero.commits,...main.commits,...fromRelay].map(c=>[c.sha,c])).values()].sort((a,b)=>Date.parse(b.at)-Date.parse(a.at))
  const digest=await fingerprint(course)
  let board,report
  const valid=new Set()
  for(const candidate of new Set([hero.resultAtHead,main.resultAtHead,hero.result,main.result,snapshot])){
    if(!candidate?.results||candidate.course!==snapshot.course)continue
    try{
      const evaluated=score(course,candidate,digest)
      valid.add(candidate)
      if(!board||Date.parse(candidate.updated)>Date.parse(report.updated)){board=evaluated;report=candidate}
    }catch{}
  }
  if(!board)return Response.json({error:'No valid test report'},{status:503})
  const totals=evaluate(compact(board,report.seimyOriginalPercent),integrated,await evidence,rows,Date.now(),pulls)
  const commits=timelineCommits(integrated,pulls,items,relay?.data?.pullCommits)
  const feedOnline=hasItems&&!relay.stale
  const heads={main:main.head,hero:hero.head}
  const reportOnline=[hero,main].every(b=>b.newer!==false&&valid.has(b.newer?b.resultAtHead:b.result))
  const archive=await history
  // Use the same validated checks, owners and priority order as the dashboard.
  // Agents must not retire tasks using raw report claims or activity counts.
  const {assignments}=teamScore(board,{},report.seimyOriginalPercent)
  const {bins,groups,leads}=finishPlan(board.checks,assignments)
  const workPlan=reportOnline?{
    updated:report.updated,groups,passed:bins.pass,
    later:Object.fromEntries(['Hero','Seimy'].map(name=>[name,Object.fromEntries(
      ['verify','approval','blocked'].map(k=>[k,bins[k].filter(id=>leads.get(id)===name)])
    )]))
  }:null
  return Response.json({glory,buildStatus,pulls:archive.length?publicPulls([...pulls,...archive]):pulls,
    relayActivity:relaySummary(rows),report,workPlan,commits,...totals,scoreModel,
    checkedAt:Date.now(),heads,reportOnline,mainOnline:!!heads.main,
    feedRecovered:relay?.recovered===true,relay:rows!==null,branchOnline:!!heads.hero,feedOnline,prOnline:Array.isArray(livePulls)||feedOnline},{
    headers:{'Cache-Control':'no-store','X-Content-Type-Options':'nosniff'}
  })
}
