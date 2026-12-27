// Both public pages run this exact estimator. The private input is transient.
// Return public counts and checkpoint shares only, never local record details.
import {estimate,pullEvidence,localRows,members} from './signals.mjs'
import {publicPulls} from './public/pulls.mjs'
import {teamScore} from './public/team-score.mjs'

export async function readActivity(env){
  if(!env.STATUS)return null
  const read=prefix=>Promise.all(members.map(i=>env.STATUS.get(prefix+i,'json')))
  const [people,activity]=await Promise.all([read('user'),read('activity:')])
  return localRows(people,activity,Date.now())
}

// Only build this projection from a validated course and report. Never pack
// a note, author name, machine path, private file or raw activity record.
export function compact(board,original){
  return {original,checks:board.checks.map(c=>[c.id,c.stage,c.kind,c.state,c.evidence?.milestone||null])}
}

export function evaluate(input,commits,items,rows,now=Date.now(),pulls=publicPulls(items)){
  const checks=input.checks.map(([id,stage,kind,state,milestone])=>({id,stage,kind,state,evidence:{milestone}}))
  const signals={}
  const report={results:Object.fromEntries(checks.map(c=>[c.id,c]))}
  const units=estimate({stages:[{checks}]},report,commits,rows||[],now,signals,pullEvidence(pulls,items))
  const {percent,people}=teamScore({checks},signals,input.original)
  return {units,signals,percent,people:people.map(({name,points,cap})=>({name,points,cap}))}
}

export function withLiveTeam(data,rows,now=Date.now()){
  if(!data?.progress?.inputs)return data
  const commits=data.commits.map(c=>({sha:c.id,title:String(c.title).slice(0,145),at:c.date,merge:!!c.merge}))
  const {percent,people}=evaluate(data.progress.inputs,commits,data.items,rows,now)
  return {...data,progress:{...data.progress,live:percent,people}}
}
