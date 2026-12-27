// Only score a named checkpoint. A category, author or branch alone does not
// identify a task. File lists take precedence over titles when available.
export const members=[0,1,2,3]
const phrases={
  'base-content':/\bbase (?:game|content|dump|archives?)\b/,
  'dlc-content':/\bdlc (?:files|dump|archives?|content)\b/,
  'global-rules':/\b(?:shared values|global rules)\b/,
  'invalid-inputs':/\b(?:invalid|malformed) (?:dump|archive|input) handling\b/,
  'strict-floats':/\b(?:strict floats?|floating point settings|fp contraction)\b/,
  'menu-boot':/\b(?:boot (?:to |into )?(?:the )?menus?|menu boot)\b/,
  'repeat-match':/\b(?:repeatable match|match reproducibility|independent match replays?)\b/,
  'vulkan-output':/\bvulkan (?:draw\w*|render\w*|output|present\w*|preview|swapchain)\b/,
  'rewind-match':/\b(?:real match rollback|match rewinds?|rewind a match|rollback in a match)\b/,
  'rollback-budget':/\b(?:rollback (?:budget|timing|deadline|cost)|resimulation (?:timing|budget)|12 ms deadline)\b/,
  'defense-rollback':/\b(?:hitlag corrections?|defen[cs]e rewind|defensive (?:input )?(?:correction|rollback))\b/,
  'gesture-fixture':/\b(?:gesture (?:recognition|fixture)|technique detection)\b/,
  'input-buffer':/\b(?:action|input) buffer(?:ing|s)?\b/,
  'rule-fixture':/\brule calculations?\b/,
  'directional-influence':/\b(?:directional influence|di angle|launch di)\b/,
  'smash-di':/\b(?:smash di|sdi)\b/,
  'automatic-di':/\b(?:automatic sdi|asdi)\b/,
  'crouch-cancel':/\bcrouch cancel\w*\b/,
  'auto-l-cancel':/\bauto(?:matic)? l cancel\w*\b/,
  'manual-l-cancel':/\bmanual l cancel\w*\b/,
  'main-menu':/\bmain menu\b/,
  'fighter-select':/\b(?:fighter|character) select(?:ion)?\b/,
  'stage-select':/\bstage select(?:ion)?\b/,
  'menu-navigation':/\b(?:menu (?:navigation|flow)|join all menus|menus into one flow)\b/,
  'code-menu':/\b(?:gameplay options|code menu)\b/,
  'portrait-art':/\b(?:fighter|roster|outfit) portraits?\b|\bportrait(?:s)? (?:provenance|of each outfit)\b/,
  'costume-selection':/\b(?:costume|outfit) select(?:ion)?\b/,
  'stage-collision':/\b(?:stage (?:geometry|collision)|alternate collision)\b/,
  'stage-camera':/\b(?:stage|alternate) camera\b/,
  'stage-blast-zones':/\b(?:stage|alternate) blast zones?\b/,
  'te-access':/\b(?:button remapping|player options|accessibility controls|controller remapping)\b/,
  'te-stages':/\b(?:stage alternates?|alternate stage controls|stage variants?)\b/,
  'te-outfits':/\b(?:tag outfits?|team costumes?|tag costumes?)\b/,
  'te-friendlies':/\bfriendlies\b/,
  'te-training':/\b(?:practice controls?|training mode|training overlays?)\b/,
  'te-replays':/\breplay (?:controls?|autosave|playback|browser|exports?)\b/,
  'mechanic-coverage':/\bmechanic inventory\b/,
  'content-audit':/\b(?:content inventory|roster audit|outfit inventory)\b/
}
const paths=[
  [/^(?:game|tests)\/presentation\/(?:menus?|menu_pads)\.(?:h|cpp)$/, 'menu-navigation'],
  [/^(?:game|tests)\/presentation\/options\.(?:h|cpp)$/, 'te-access'],
  [/^(?:game|tests|tools)\/presentation\/(?:fighter_screen|screen)\.(?:h|cpp|py)$/, 'fighter-select'],
  [/^(?:game|tests)\/presentation\/host_files\.h$/, 'te-outfits'],
  [/^(?:game|tests)\/presentation\/outfits\.(?:h|cpp)$/, 'costume-selection'],
  [/^(?:tools|tests)\/presentation\/(?:test_)?(?:roster|recolor|outfits)\.py$/, 'content-audit'],
  [/^(?:tools|tests)\/presentation\/(?:test_)?(?:portraits|textures)\.py$/, 'portrait-art'],
  [/^(?:game|tests)\/presentation\/stages\.(?:h|cpp)$/, 'stage-select'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/(?:test_)?(?:stage_files|stage_geometry|stages)\.(?:py|h|cpp)$/, 'te-stages'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/friendlies\.(?:h|cpp|py)$/, 'te-friendlies'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/practice\.(?:h|cpp|py)$/, 'te-training'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/replays\.(?:h|cpp|py)$/, 'te-replays'],
  [/^(?:game|tests\/game)\/crouch\.(?:cpp|h)$/, 'crouch-cancel'],
  [/^(?:game|tests\/game)\/techniques\.(?:cpp|h)$/, 'gesture-fixture'],
  [/^tests\/session\/defense_rewind\.cpp$/, 'defense-rollback'],
  [/^tests\/session\/test_timing\.py$/, 'rollback-budget'],
  [/^(?:runtime|tests)\/gfx\/vulkan_draw\.(?:cpp|h)$/, 'vulkan-output']
]
function named(title){
  if(typeof title!=='string')return []
  const text=title.toLowerCase().replace(/[-_]+/g,' ')
  if(/\b(?:tracker|docs?|documentation|handoff|tasklist|roadmap)\b/.test(text))return []
  return Object.keys(phrases).filter(id=>phrases[id].test(text) && !(id==='smash-di' && /\bautomatic sdi\b/.test(text)))
}
function targets(item){
  if(!item.files?.length)return named(item.title)
  const ids=new Set()
  for(const file of item.files){
    if(typeof file!=='string')continue
    for(const [pattern,id] of paths)if(pattern.test(file))ids.add(id)
  }
  return ids
}
// Public timeline rows deliberately omit filenames. Match them to Relay only
// for scoring and discard lists from superseded revisions of the same PR.
export function pullEvidence(pulls,items){
  return pulls.map(p=>{
    const source=items.find(r=>r?.pr===true&&r.id===p.id&&Array.isArray(r.files)&&r.files.length&&
      (r.head&&p.head?r.head===p.head:Date.parse(r.date)===Date.parse(p.date)))
    return {...p,files:source?.files}
  })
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
export function estimate(course,report,commits,rows,now,signals={},pulls=[]){
  const published=new Map(), machines=new Map()
  const credit=(item,points)=>{
    for(const id of targets(item))published.set(id,Math.max(points,published.get(id)||0))
  }
  // The caller passes the deduplicated public PRs, including merged work.
  const heads=new Set()
  for(const p of pulls){
    if(p.closed&&!p.merged)continue
    if(p.head)heads.add(p.head)
    credit(p,p.merged?15:10)
  }
  for(const c of commits){
    const age=now-Date.parse(c.at)
    if(!c.merge&&!heads.has(c.sha)&&age>=0&&age<7*86400000)credit(c,15)
  }
  for(const r of rows){
    if(!members.includes(r.who)||!Number.isSafeInteger(r.at)||r.at>now+5000||now-r.at>=86400000||
      !(r.type==='commit'||r.type==='activity'||r.changed>0||r.ahead>0||r.outside>0))continue
    for(const topic of r.topics)for(const id of named(topic)){
      if(!machines.has(id))machines.set(id,new Set())
      machines.get(id).add(r.who)
    }
  }
  let units=0
  for(const s of course.stages)for(const check of s.checks){
    const id=check.id
    if(report.results?.[id]?.state!=='active')continue
    signals[id]=25+(published.get(id)||0)+Math.min(3,machines.get(id)?.size||0)*10
    units+=signals[id]
  }
  return units
}
