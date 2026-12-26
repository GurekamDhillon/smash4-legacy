// A snapshot is a hint, never an extra passed test. Collapse repeated events by checkpoint.
export const members=[0,1,2,3]
const map={
  setup:/\b(setup|privacy|dump|reproduc|build guards|toolchain|handoff|wii u import)/i,
  native:/\b(rpx|recomp|dispatch|build|runtime|heap|compiler|compile|native|os service|import|tooling|lock)/i,
  match:/\b(controller|input|match|gamecube|audio|sound|screen|gpu|video|boot|gx2|graphics|renderer|vulkan|launch)/i,
  rollback:/\b(rollback|rewind|snapshot|checkpoint|replay|resimulat|savestate)/i,
  online:/\b(network|enet|online|peers?|subframe|multiplayer|lobby|matchmaking|early input|session|rematch)/i,
  motion:/\b(motion|dash|movement|wavedash|wavebounce|b-reverse|pivot|dacus|gesture|buffer)/i,
  combat:/\b(attack|combat|gameplay|hitbox|physics|training|landing|dodge|damage|knockback|crouch|SDI|ASDI|DI\b|influence|L[-_]cancel)/i,
  roster:/\b(roster|character|fighter|veteran|moveset|costume)/i,
  style:/\b(menus?|presentation|outfit|artwork|portrait|visual style|levels|stage select|skin|hud|legacy[ _-]te|costume)/i,
  release:/\b(install|packag|distribution|release|platform|credits)/i
}
export function localRows(people,activity,now){
  const rows=[]
  const fresh=x=>Number.isSafeInteger(x)&&x<=now+5000&&now-x<86400000
  for(const i of members){
    const raw=people[i]
    const add=(r,type,at)=>{
      if(r?.p!==1||!fresh(at))return
      const n=v=>Number.isSafeInteger(v)&&v>=0?v:null
      const topics=Array.isArray(r.topics)?r.topics.filter(t=>typeof t==='string' && t.length<=64).slice(0,10):[]
      rows.push({who:i,at,type,topics,changed:n(r.changed),ahead:n(r.ahead),outside:n(r.outside),lastCommit:n(r.lastCommit)||n(r.commit),branch:typeof r.branch==='string'?r.branch.slice(0,100):''})
    }
    if(raw&&fresh(raw.time)){
      for(const r of raw.data||[])add(r,'snapshot',raw.time)
      for(const r of raw.history||[])add(r,r.commit?'commit':'change',r.at)
    }
    for(const r of activity[i]||[])add(r,'activity',r.at)
  }
  return rows.sort((a,b)=>b.at-a.at)
}
export function estimate(course,report,commits,rows,now,signals={}){
  const within=commits.filter(c=>now-Date.parse(c.at)<7*86400000 && Date.parse(c.at)<=now)
  let units=0
  for(const s of course.stages){
    const match=map[s.id]
    if(!match)continue
    const published=within.some(c=>!c.merge&&match.test(c.title))
    const machines=new Set(rows.filter(r=>members.includes(r.who)&&r.topics.some(t=>match.test(t)) &&
      (r.type==='commit'||r.type==='activity'||r.changed>0||r.ahead>0||r.outside>0)).map(r=>r.who))
    for(const check of s.checks){
      if(report.results?.[check.id]?.state!=='active')continue
      signals[check.id]=25+(published?15:0)+Math.min(3,machines.size)*10
      units+=signals[check.id]
    }
  }
  return units
}
