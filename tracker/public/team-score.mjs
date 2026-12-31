import {milestones} from './rules.mjs'
// Scope weights represent the four workstreams, independent of commit authors.
// Only unfinished work moved to Peace and T26. Seimy reported against her original 50.
const peace=[
  [4,'costume-selection te-outfits','Costumes'], [4,'portrait-art content-audit','Art and inventory'],
  [2,'menu-navigation menu-style','Menu design'], [3,'te-access code-menu','Accessibility']
]
const t26=[
  [4,'legal-stages stage-collision stage-camera stage-blast-zones te-stages','Stages'],
  [3,'te-friendlies','Friendlies'], [3,'te-training','Practice'], [2,'te-replays','Replays'],
  [2,'vanilla-direct legacy-direct','Direct play'], [1,'platform-regression','Platform checks']
]
const hero=[
  [6,'rollback','Rollback'],[5,'online','Online'],[9,'motion combat','Movement and combat'],[9,'roster','Roster'],[3,'release','Release'],
  [4,'match setup','Devices and profiles']
]
const devices=new Set('launcher-profiles driver-fixture pad-fixture usb-fixture pcm-fixture response-fixture match-input gamecube-pad standard-pad audio-output input-latency driver-traces vanilla-match legacy-match'.split(' '))
// The first 44% report is paired with the actual checklist at 9f88051.
// At today's ownership split, 22 checks passed and 11 had started in this
// scope. Only progress beyond that snapshot can spend the remaining 14 pts.
const initialDone=new Set('update-check disc-stats toolchain source-privacy build-guards handoff-merge base-preflight rpx-analysis dispatch-table startup-guards generated-compile import-coverage storage-fixture service-fixture audio-fixture aperture-fixture video-fixture native-launch build-reuse preview-fixture scanout-fixture te-inventory'.split(' '))
const initialStarted=new Set('base-content dlc-content global-rules invalid-inputs strict-floats menu-boot repeat-match vulkan-output main-menu fighter-select stage-select'.split(' '))
export function afterHandoff(checks,signals,base,reported){
  const floor=Math.max(base,(reported||0)/2)
  // A later report can include the same work. Keep the gain measured from
  // the original 44% snapshot and take the higher estimate, never their sum.
  if(reported==null||reported<44)return floor
  let left=0,gain=0
  for(const c of checks){
    const old=initialDone.has(c.id)?100:initialStarted.has(c.id)?25:0
    left+=100-old
    gain+=Math.max(0,checkShare(c,signals?.[c.id])-old)
  }
  return Math.max(floor,22+(left?14*gain/left:0))
}
// Keep the highest supported stage. Duplicate pushes, hosts and test reports
// must never add a second copy of work already represented in the estimate.
export function checkShare(check,signal){
  if(check.state==='pass')return 100
  if(check.state==='pending'&&check.kind!=='approval'&&[10,15,20].includes(signal))return signal
  if(check.state!=='active')return 0
  const reviewed=milestones[check.evidence?.milestone]?.share||25
  return Math.max(reviewed,Number.isInteger(signal)&&signal>=25&&signal<=70?signal:25)
}
export function teamScore(board,signals={},reported=null){
  return calculate(board,signals,reported)
}

// Allocate only the unearned part of each workstream for planning. An
// earlier progress report can cover several checks without naming them.
// Spread that adjustment over the outstanding work, never over passes.
// This estimate is downstream of calculate and cannot award credit.
export function remainingPoints(board,signals={},reported=null){
  const rows=new Map()
  const {people}=calculate(board,signals,reported,(owner,label,cap,checks)=>{
    const list=rows.get(owner)||[]
    for(const c of checks)list.push([c.id,cap*(100-checkShare(c,signals?.[c.id]))/(100*checks.length)])
    rows.set(owner,list)
  })
  const points=new Map()
  for(const {name,cap,raw} of people){
    const list=rows.get(name)
    const gap=list.reduce((sum,[,amount])=>sum+amount,0)
    const factor=gap?Math.max(0,cap-raw)/gap:0
    for(const [id,amount] of list)points.set(id,amount*factor)
  }
  return points
}

// Keep the public score payload unchanged. Capture the groups from the same
// scoring pass, before the historical adjustment and per-owner flooring.
export function teamBreakdown(board,signals={},reported=null){
  const groups={}
  const current=calculate(board,signals,reported,(owner,label,cap,checks,raw)=>{
    const passed=checks.filter(c=>c.state==='pass').length
    const rows=groups[owner]??=[]
    rows.push({label,cap,passed,count:checks.length,raw})
  })
  const retained=teamScore(board,{},reported)
  const details={}
  for(const [i,{name,raw}] of current.people.entries()){
    const checklist=groups[name].reduce((total,group)=>total+group.raw,0)
    const base=retained.people[i].raw
    details[name]={groups:groups[name],checklist,adjustment:raw-checklist,base,activity:raw-base,raw}
  }
  return {current,retained,details}
}
function calculate(board,signals,reported,record){
  const open=new Map(board.checks.map(c=>[c.id,c]))
  const assignments={Hero:[],Seimy:[],Peace:[],T26:[]}
  function group(owner,weight,checks,label){
    if(!checks.length)throw Error('Empty project group')
    let earned=0
    for(const c of checks){
      if(!c||!open.delete(c.id))throw Error('Duplicate or unknown project check')
      assignments[owner].push(c.id)
      earned+=checkShare(c,signals?.[c.id])/100
    }
    const raw=weight*earned/checks.length
    record?.(owner,label,weight,checks,raw)
    return raw
  }
  const named=(owner,groups)=>groups.reduce((sum,[w,ids,label])=>sum+group(owner,w,ids.split(' ').map(id=>open.get(id)),label),0)
  const p=named('Peace',peace), t=named('T26',t26)
  const h=hero.reduce((sum,[w,stages,label])=>sum+group('Hero',w,[...open.values()].filter(c=>stages.split(' ').includes(c.stage)&&
    (!['match','setup'].includes(c.stage)||devices.has(c.id))),label),0)
  const remaining=[...open.values()]
  const s=group('Seimy',36,remaining,'Build and graphics')
  const claim=Number.isFinite(reported)&&reported>=0&&reported<=72?reported:null
  const credited=afterHandoff(remaining,signals,s,claim)
  const people=[
    ['Hero',36,h,'Gameplay, devices & online'],
    ['Seimy',36,credited,claim===null?'Build & graphics':claim+'% reported on original 50'+
      (claim>=44 && credited>claim/2?' · +'+(Math.floor((credited-claim/2)*10+1e-7)/10).toFixed(1)+' tracked':'')],
    ['Peace',13,p,'Menus, outfits & access'],
    ['T26',15,t,'Stages, offline & compatibility']
  ].map(([name,cap,value,detail])=>({name,cap,detail,raw:value,points:Math.floor(value*10+1e-7)/10}))
  // Keep fractions across workstreams. Truncate only the displayed project
  // total. Cards retain their own conservative one-decimal values.
  const sum=Math.floor(people.reduce((a,m)=>a+m.raw,0)*10+1e-7)/10
  return {people,assignments,percent:board.checks.every(c=>c.state==='pass')?100:Math.min(99.9,sum)}
}
