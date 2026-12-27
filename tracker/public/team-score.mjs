import {milestones} from './rules.mjs'
// Scope weights represent the four workstreams, independent of commit authors.
// Only unfinished work moved to Peace and T26. Seimy reported against her original 50.
const peace=[
  [4,'costume-selection te-outfits'], [4,'portrait-art content-audit'],
  [2,'menu-navigation menu-style'], [3,'te-access code-menu']
]
const t26=[
  [4,'legal-stages stage-collision stage-camera stage-blast-zones te-stages'],
  [3,'te-friendlies'], [3,'te-training'], [2,'te-replays'],
  [2,'vanilla-direct legacy-direct'], [1,'platform-regression']
]
const hero=[
  [6,'rollback'],[5,'online'],[9,'motion combat'],[9,'roster'],[3,'release'],
  [4,'match setup']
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
  const open=new Map(board.checks.map(c=>[c.id,c]))
  const assignments={Hero:[],Seimy:[],Peace:[],T26:[]}
  function group(owner,weight,checks){
    if(!checks.length)throw Error('Empty project group')
    let earned=0
    for(const c of checks){
      if(!c||!open.delete(c.id))throw Error('Duplicate or unknown project check')
      assignments[owner].push(c.id)
      earned+=checkShare(c,signals?.[c.id])/100
    }
    return weight*earned/checks.length
  }
  const named=(owner,groups)=>groups.reduce((sum,[w,ids])=>sum+group(owner,w,ids.split(' ').map(id=>open.get(id))),0)
  const p=named('Peace',peace), t=named('T26',t26)
  const h=hero.reduce((sum,[w,stages])=>sum+group('Hero',w,[...open.values()].filter(c=>stages.split(' ').includes(c.stage)&&
    (!['match','setup'].includes(c.stage)||devices.has(c.id)))),0)
  const remaining=[...open.values()]
  const s=group('Seimy',36,remaining)
  const claim=Number.isFinite(reported)&&reported>=0&&reported<=72?reported:null
  const credited=afterHandoff(remaining,signals,s,claim)
  const people=[
    ['Hero',36,h,'Gameplay, devices & online'],
    ['Seimy',36,credited,claim===null?'Build & graphics':claim+'% reported on original 50'+
      (claim>=44 && credited>claim/2?' · +'+(Math.floor((credited-claim/2)*10+1e-7)/10).toFixed(1)+' tracked':'')],
    ['Peace',13,p,'Menus, outfits & access'],
    ['T26',15,t,'Stages, offline & compatibility']
  ].map(([name,cap,value,detail])=>({name,cap,detail,raw:value,points:Math.floor(value*10+1e-7)/10}))
  const sum=Math.round(people.reduce((a,m)=>a+m.points,0)*10)/10
  return {people,assignments,percent:board.checks.every(c=>c.state==='pass')?100:Math.min(99.9,sum)}
}
