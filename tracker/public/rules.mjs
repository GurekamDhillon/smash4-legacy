// Only evidence for the pinned criteria counts. Commits are activity, never test results.
export const labels = {pass:'Verified', active:'In progress', blocked:'Blocked', pending:'To test', failed:'Failed'}
export const kinds = {fixture:'Simulation',source:'Source check',reference:'Reference comparison',device:'Hardware',match:'Real match',network:'Live network',approval:'Sign-off'}
export const stages = ['setup','native','match','rollback','online','motion','combat','roster','style','release']
export const git = 'https://github.com/seiiimy/smash4-legacy'
// Re-pin only after reviewing the full roster, mechanics and evidence requirements.
export const reviewedDigest = '8dae588bc320fcc62351796feb5b13d09cf0126c069cd2bbd5685100b2bd3c48'
let reviewedText
const localReferences = new Set(['disc-stats','global-rules','parameter-table'])
const sha = x => typeof x === 'string' && /^[a-f0-9]{40}$/.test(x)
// These stages describe partial evidence only. They never satisfy qualifies().
export const milestones = Object.freeze({
  code: {share:40,label:'Implementation'},
  fixture: {share:50,label:'Isolated tests'},
  integration: {share:75,label:'Integrated simulation'},
  partial: {share:82.5,label:'Partial title test'},
  demonstrated: {share:90,label:'Demonstrated in game · validation pending'}
})
const str = (s,n=1) => typeof s === 'string' && s.trim().length >= n && s.length <= 1000
const validDate = s => str(s) && /^\d{4}-\d\d-\d\dT/.test(s) && Number.isFinite(Date.parse(s)) && Date.parse(s)<=Date.now()+300000
const path = x => str(x) && !x.includes('..') && x.split('/').every(part=>
  /^[\w.-]+$/.test(part) && !part.endsWith('.') && !/^(?:private|\.git)$/i.test(part))
// A report can be committed later than the executable it verifies.
// Keep the tested revision separate for qualification and sign-off.
export function evidenceLink(r) {
  const revision=r?.demo?.proofRevision??r?.proofRevision??r?.revision
  if (!sha(revision)||!path(r?.proof)) return null
  return {revision,href:'blob/'+revision+'/'+r.proof}
}
const count = (x,n=1) => Number.isSafeInteger(x) && x>=n
// Two reviewed runs complete implementation for eligible features. Keep the
// functional evidence separate from metrics used for final acceptance.
function demonstrated(stage,c,r,candidate){
  const d=r.demo
  if(!['motion','combat','roster','style'].includes(stage)||!['match','reference'].includes(c.kind)||
     r.kind!==c.kind||r.environment!=='target'||r.revision!==candidate||!str(r.review,8)||
     r.proof!=='docs/evidence/'+c.id+'.md'||d?.check!==c.id||!sha(d.proofRevision)||d.scope!=='full-title'||
     d.profile!=='legacy'||d.completeBase!==true||d.implemented!==true||d.failures!==0||
     !str(d.observed,24)||!str(d.remaining,24)||d.observed.trim()===d.remaining.trim()||
     !Array.isArray(d.runs)||d.runs.length!==2)return false
  return d.runs.every(run=>run?.revision===candidate&&run.check===c.id&&run.observed===true&&
    count(run.frames)&&typeof run.receipt==='string'&&/^[0-9a-f]{64}$/.test(run.receipt))&&
    d.runs[0].receipt!==d.runs[1].receipt
}
const delays = m => Array.isArray(m.delays) && m.delays.every(ms=>count(ms,0)) &&
  [0,40,80,120].every(ms=>m.delays.includes(ms)) && m.players===2 && m.desyncs===0 && count(m.frames)
const trials = m => count(m.frames,10000) && m.depth===7 && m.restores===m.frames && m.differences===0
// Keep the raw verifier scope intact. Only the independent match review can
// establish playability. A matching state hash alone could be a menu or a fixture.
function matchTrial(m,revision,budget=false){
  const r=m.receipt, n=m.frames
  if(!trials(m)||m.scope!=='real-pc-match'||m.playable!==true||m.players!==2||m.completeBase!==true||
     r?.scope!=='external-unverified'||r.archive_supplied!==true||r.task7_accepted!==false||Object.hasOwn(r,'diagnostic')||
     r.headless?.revision!==revision||!str(r.headless.build)||r.straight_processes!==2||
     r.straight_rows_each!==n+6||!count(r.first_confirmed,0)||!count(r.last_confirmed)||
     r.last_confirmed-r.first_confirmed!==n-1||r.confirmed!==n||r.depth!==7||
     r.replayed_endpoints!==n||r.predicted_steps!==7*n||r.differences!==0||
     !count(r.changed_draws)||r.changed_draws>n)return false
  if(!budget)return true
  const t=r.load_plus_seven_ms
  if(t?.samples!==n||t.at_or_over_12!==0||r.all_windows_under_12_ms!==true||
     m.misses!==0||m.maxMs!==t.max||/generated-code-O0|profiled-slices/.test(r.headless.build))return false
  return [t.p50,t.p95,t.p99,t.max].every((v,i,a)=>
    Number.isFinite(v)&&v>0&&v<12&&(i===0||v>=a[i-1]))
}
// Match the receipt from tests/release/shootout.py. A launch diagnostic,
// a single fast cache state or an average across controls cannot pass.
export function shootoutPassed(m,revision) {
  if(m?.scope!=='real-pc-match'||!sha(revision)||m.revision!==revision||m.same_machine!==true||
    m.target_met!==true||!Array.isArray(m.results))return false
  const controls=new Map(['smash4pc','cemu','4glory-poyo','4glory-4xm'].map(k=>[k,new Set()]))
  const kinds=new Map()
  for(const row of m.results){
    const key=row?.control
    if(typeof key!=='string'||!/^[a-z0-9-]{1,48}$/.test(key)||!['cold','warm'].includes(row.cache)||
      row.paired!==14||row.target_met!==true||typeof row.same_rules!=='boolean'||
      row.profile!==(row.same_rules?'vanilla':'legacy'))return false
    if(key==='4glory-4xm'?row.same_rules:['smash4pc','cemu','4glory-poyo'].includes(key)&&!row.same_rules)return false
    if(!controls.has(key))controls.set(key,new Set())
    if(controls.get(key).has(row.cache)||(kinds.has(key)&&kinds.get(key)!==row.same_rules))return false
    controls.get(key).add(row.cache)
    kinds.set(key,row.same_rules)
    const {p95_work_reduction:work,p99_present_reduction:present,p95_button_reduction:button,work_interval:bounds}=row
    if(!Array.isArray(bounds)||bounds.length!==2||
      ![work,present,button,...bounds].every(v=>Number.isFinite(v)&&v>=0&&v<100)||
      work<20||bounds[0]<=0||bounds[0]>work||bounds[1]<work)return false
  }
  return [...controls.values()].every(caches=>caches.size===2)
}
// Keep synchronized with tests/release/crossplay.py. These fixed counts are
// for an independently reviewed matrix, not a total of self-reported games.
export const reviewed4Glory = '0.3.18'
export function gloryRelease(raw){
  const valid=x=>typeof x==='string'&&/^(0|[1-9]\d{0,4})\.(0|[1-9]\d{0,4})\.(0|[1-9]\d{0,4})$/.test(x)
  if(raw?.product!=='4Glory'||!valid(raw.latestVersion)||!valid(raw.minOnlineVersion))return null
  const key=x=>x.split('.').reduce((a,v)=>a*100000+Number(v),0)
  if(key(raw.latestVersion)<key(raw.minOnlineVersion))return null
  return {latest:raw.latestVersion,minimum:raw.minOnlineVersion,alpha:raw.installerRequiresAlpha===true}
}
function crossplayPassed(m,revision){
  const g=m.crossplay
  if(!count(m.platformPairs)||m.bothRoles!==true||m.differences!==0||
      g?.revision!==revision||g.scope!=='real-4glory'||g.independent!==true||
      g.version!==reviewed4Glory||g.desyncs!==0||
      JSON.stringify(g.backends)!=='["native","cemu-poyo"]'||
      JSON.stringify(g.matchedProfiles)!=='["vanilla","legacy","4xm-1.8.2"]')return false
  const required={runtimes:2,roles:2,roomSizes:7,roomGames:56,rankedGames:8,
    unrankedGames:8,directGames:24,games:96,rematches:48,correctedGames:96,
    matchedReplays:96,profileRefusals:4,versionRefusals:4}
  return Object.entries(required).every(([k,v])=>g[k]===v)
}
function qualifies(c,r) {
  if(r.kind!==c.kind || !sha(r.revision) || !path(r.proof) || !validDate(r.at) || !str(r.note,24) || !str(r.review,8))return false
  const m=r.metrics||{}
  if(c.kind==='approval' && r.review!=='Hero approved')return false
  const required=c.kind==='fixture'?'simulation':c.kind==='source'?'local':'target'
  if(r.environment!==required && !(c.kind==='reference' && r.environment==='local' && localReferences.has(c.id)))return false
  if(c.kind==='network' && (m.independent!==true || m.players!==2 || !count(m.frames) || m.desyncs!==0))return false
  if(c.id.startsWith('fighter-') && c.id!=='fighter-select' && (m.outfits<10 || !count(m.outfits,10) || m.icons!==m.outfits || m.portraits!==m.outfits || !count(m.moves) || m.failures!==0))return false
  switch(c.id){
    case 'input-latency':
      return m.physical===true && m.matchedSetup===true && m.revision===r.revision &&
        sha(m.referenceRevision) && m.referenceRevision!==r.revision && count(m.presses,30) &&
        count(m.muP95Us) && count(m.s4P95Us) && m.s4P95Us<=m.muP95Us
    case 'live-crossplay':return crossplayPassed(m,r.revision)
    case 'candidate-review':return shootoutPassed(m.shootout,r.revision)
    case 'vanilla-match':case 'legacy-match':case 'first-match':case 'match-input':case 'repeat-match':
      return m.playable===true && count(m.inputs) && count(m.frames) && count(m.pictures) && (c.id!=='repeat-match'|| (count(m.runs,2)&&m.differences===0))
    case 'generated-compile':return m.linked===true && count(m.files) && m.compiled===m.files && m.errors===0
    case 'import-coverage':return count(m.requested) && m.resolved===m.requested && m.missing===0
    case 'roster-catalog':return m.fighters===58 && count(m.minOutfits,10) && m.missing===0
    case 'rewind-windows':case 'rewind-linux':return trials(m)
    case 'rewind-match':return matchTrial(m,r.revision)
    case 'rollback-budget':return matchTrial(m,r.revision,true)
    case 'simulated-delay':case 'native-loopback':return delays(m)
    case 'simulated-loss':return count(m.drops) && count(m.duplicates) && count(m.reordered) && m.desyncs===0 && m.players===2 && count(m.frames)
    case 'early-input-off':return m.provisional===0 && count(m.frames) && m.desyncs===0
    case 'early-input-fixture':case 'live-subframe':return count(m.provisional) && count(m.frames) && m.desyncs===0 && m.corrected===true && (c.id!=='live-subframe'||(Number.isFinite(m.gainMs)&&m.gainMs>0))
    case 'vanilla-direct':case 'legacy-direct':return count(m.corrections)&&count(m.rematches)&&m.stock===(c.id==='vanilla-direct')&&m.differences===0
    case 'live-rollback':return count(m.corrections) && m.differences===0
    default:if(/^online-\d+ms$/.test(c.id))return m.delayMs===Number(c.id.slice(7,-2))
      return true
  }
}

export async function fingerprint(course) {
  const text=JSON.stringify(course)
  const digest=await crypto.subtle.digest('SHA-256',new TextEncoder().encode(text))
  const key=Array.from(new Uint8Array(digest),x=>x.toString(16).padStart(2,'0')).join('')
  if(key===reviewedDigest)reviewedText=text
  return key
}

// Call fingerprint first. Compare the actual course too, in case it changed after hashing.
export function score(course,report,expected) {
  if(!expected || report?.course!==expected || !validDate(report.updated) || report.version!==1 || !report.results || !Array.isArray(report.events))throw Error('Results do not match this course')
  if(!Array.isArray(course.stages)||course.stages.map(s=>s.id).join()!==stages.join())throw Error('Checkpoint list changed')
  const seen=new Set(),checks=[]
  const mapped=course.stages.map(s=>{
    if(!s.checks.length)throw Error('Checkpoint has no tests')
    return {...s,checks:s.checks.map(c=>{
      if(!/^[a-z0-9-]+$/.test(c.id)||seen.has(c.id)||!Object.hasOwn(kinds,c.kind)||!str(c.test)||!str(c.name))throw Error('Invalid check')
      seen.add(c.id)
      const r=report.results[c.id]
      if(r && (!Object.hasOwn(labels,r.state) || !str(r.note) || !validDate(r.at) || Date.parse(r.at)>Date.parse(report.updated)))throw Error('Invalid result '+c.id)
      if(r?.state==='pass'&&!qualifies(c,r))throw Error('Incomplete evidence for '+c.id)
      if(r?.milestone!==undefined && (r.state!=='active'||typeof r.milestone!=='string'||
        !Object.hasOwn(milestones,r.milestone)||!sha(r.revision)||!path(r.proof)||!str(r.note,24)))
        throw Error('Invalid progress evidence for '+c.id)
      if(r?.milestone==='demonstrated' ? !demonstrated(s.id,c,r,report.demoRevision) : r?.demo!==undefined)
        throw Error('Invalid demonstration for '+c.id)
      const result={...c,stage:s.id,group:s.name,state:r?.state||'pending',evidence:r}
      checks.push(result)
      return result
    })}
  })
  if(Object.keys(report.results).some(k=>!seen.has(k)))throw Error('Unknown test ID')
  if(report.events.some(v=>!validDate(v.at)||!str(v.name)||!str(v.note)||!seen.has(v.id)))throw Error('Invalid milestone')
  const finish=checks.find(c=>c.id==='release-approval')
  if(!finish || checks.length!==282)throw Error('Incomplete release criteria')
  if(expected!==reviewedDigest || JSON.stringify(course)!==reviewedText)throw Error('Unreviewed course')
  if(finish.state==='pass' && checks.some(c=>c.state!=='pass'|| c.evidence.revision!==finish.evidence.revision || Date.parse(c.evidence.at)>Date.parse(finish.evidence.at)))throw Error('Sign-off requires all checks on the same reviewed candidate')
  const totals=Object.fromEntries(Object.keys(labels).map(k=>[k,checks.filter(c=>c.state===k).length]))
  return {stages:mapped,checks,totals,updated:report.updated,events:report.events,percent:Math.floor(1000*totals.pass/checks.length)/10}
}
