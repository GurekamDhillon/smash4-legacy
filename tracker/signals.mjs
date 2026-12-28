// Only score a named checkpoint. A category, author or branch alone does not
// identify a task. File lists take precedence over titles when available.
export const members=[0,1,2,3]
const phrases={
  'match-input':/\b(?:player input responses|independent pad responses)\b/,
  'disconnect-recovery':/\b(?:rematch timing|reconnect recovery)\b/,
  'graphics-fixture':/\bgraphics comparison\b/,
  'sixty-fps':/\bframe pacing benchmark\b/,
  'high-refresh':/\bhigh refresh presentation\b/,
  'shield-sdi':/\bshield sdi\b/,
  'roster-catalog':/\bfighter source audit\b/,
  'live-rollback':/\bpeer correction trial\b/,
  'base-content':/\bbase (?:game|content|dump|archives?)\b/,
  'dlc-content':/\bdlc (?:files|dump|archives?|content)\b/,
  'global-rules':/\b(?:shared values|global rules)\b/,
  'invalid-inputs':/\b(?:invalid|malformed) (?:dump|archive|input) handling\b/,
  'strict-floats':/\b(?:strict floats?|floating point settings|fp contraction)\b/,
  'menu-boot':/\b(?:boot (?:to |into )?(?:the )?menus?|menu boot)\b/,
  'repeat-match':/\b(?:repeatable match|match reproducibility|independent match replays?)\b/,
  'vulkan-output':/\b(?:vulkan (?:draw\w*|render\w*|output|present\w*|preview|swapchain)|queued presents from skips)\b/,
  'rewind-match':/\b(?:real match rollback|match rewinds?|rewind a match|rollback in a match|seven frame corrections?|two player corrections? on (?:explicitly marked )?partial titles)\b/,
  'rollback-budget':/\b(?:rollback (?:budget|timings?|deadline|cost|page scans)|resimulation (?:timings?|budget)|12 ms deadline|replay windows? under budget)\b/,
  'live-subframe':/\b(?:sub ?frame (?:rollback|predictions?|input(?:s| events?)?|controller reports?|pad reports?|samples?)|early (?:input|pad) (?:predictions?|sampling|reports?|rollback|corrections?|transport)|provisional (?:input|pad) samples?)\b/,
  'defense-rollback':/\b(?:hitlag corrections?|defen[cs]e rewind|defensive (?:input )?(?:correction|rollback))\b/,
  'gesture-fixture':/\b(?:gesture (?:recognition|fixture)|technique detection|reverse and pivot inputs)\b/,
  'input-buffer':/\b(?:(?:action|input) buffer(?:ing|s)?|per player action windows?)\b/,
  'rule-fixture':/\brule calculations?\b/,
  'directional-influence':/\b(?:directional influence|di angle|launch di|signed launch steering)\b/,
  'smash-di':/\b(?:smash di|(?<!shield )sdi)\b/,
  'automatic-di':/\b(?:automatic sdi|asdi)\b/,
  'crouch-cancel':/\bcrouch cancel\w*\b/,
  'auto-l-cancel':/\b(?:auto(?:matic)? l cancel\w*|default to automatic landings)\b/,
  'manual-l-cancel':/\bmanual l cancel\w*\b/,
  'main-menu':/\bmain menu\b/,
  'fighter-select':/\b(?:(?:fighter|character) select(?:ion)?|p2 (?:fighter )?layers|player two['’]s own layers)\b/,
  'stage-select':/\bstage select(?:ion)?\b/,
  'menu-navigation':/\b(?:menu (?:navigation|flow)|join all menus|menus into one flow)\b/,
  'code-menu':/\b(?:gameplay options|code menu)\b/,
  'portrait-art':/\b(?:fighter|roster|outfit) portraits?\b|\bportrait(?:s)? (?:provenance|of each outfit)\b/,
  'costume-selection':/\b(?:costume|outfit) select(?:ion)?\b/,
  'legal-stages':/\blegal stages\b/,
  'platform-regression':/\bplatform regression\b/,
  'stage-collision':/\b(?:stage (?:geometry|collision)|alternate collision)\b/,
  'stage-camera':/\b(?:stage|alternate) camera\b/,
  'stage-blast-zones':/\b(?:stage|alternate) blast zones?\b/,
  'te-access':/\b(?:button remapping|player options|accessibility controls|controller remapping)\b/,
  'te-stages':/\b(?:stage alternates?|alternate stage controls|stage variants?)\b/,
  'te-outfits':/\b(?:tag outfits?|team costumes?|tag costumes?|tags and outfits on disk)\b/,
  'te-friendlies':/\bfriendlies\b/,
  'te-training':/\b(?:practice controls?|training mode|training overlays?)\b/,
  'te-replays':/\breplay (?:controls?|autosave|playback|browser|exports?)\b/,
  'mechanic-coverage':/\bmechanic inventory\b/,
  'content-audit':/\b(?:content inventory|roster audit|outfit inventory|ten whole outfits|outfit export paths)\b/
}
const paths=[
  [/^tests\/rollback\/pad_responses\.cpp$/, 'match-input'],
  [/^tests\/netplay\/rematch_timing\.cpp$/, 'disconnect-recovery'],
  [/^tests\/driver\/(?:test_)?probe_match\.py$/, 'repeat-match'],
  [/^tests\/rollback\/(?:test_)?correction_cost\.(?:cpp|py)$/, 'rollback-budget'],
  [/^tests\/rollback\/(?:test_)?checkpoint_pair\.py$/, 'live-rollback'],
  [/^tests\/netplay\/late_hints\.cpp$/, 'live-subframe'],

  [/^(?:game|tests\/game)\/shield\.(?:h|cpp)$/, 'shield-sdi'],
  [/^tools\/hero_moves\.py$/, 'roster-catalog'],
  [/^tests\/gfx\/(?:compare|latte|reference)\.(?:cpp|h)$/, 'graphics-fixture'],
  [/^tests\/gfx\/present_pacing\.cpp$/, 'high-refresh'],
  [/^tests\/gfx\/speed\.cpp$/, 'sixty-fps'],
  [/^(?:tests\/driver\/test_card_check|tools\/card_check)\.py$/, 'vulkan-output'],
  [/^runtime\/gfx\/(?:vulkan[^/]*|shaders?)\.(?:cpp|h)$/, 'vulkan-output'],
  [/^tests\/game\/gesture_fixture\.cpp$/, 'gesture-fixture'],
  [/^(?:tests\/game\/rule_fixture\.cpp|game\/rule_binding\.h)$/, 'rule-fixture'],
  [/^tools\/hero_roster\.py$/, 'roster-catalog'],
  [/^(?:launcher\/outfit_pack\.py|runtime\/files\/outfits\.h)$/, 'costume-selection'],
  [/^tests\/rollback\/checkpoint_pair\.py$/, 'live-rollback'],
  [/^(?:host\/confirmed_audio\.h|tests\/session\/session_io\.cpp)$/, 'rewind-output'],
  [/^(?:game|tests)\/presentation\/(?:menus?|menu_pads)\.(?:h|cpp)$/, 'menu-navigation'],
  [/^(?:game|tests)\/presentation\/options\.(?:h|cpp)$/, 'te-access'],
  [/^(?:game|tests|tools)\/presentation\/(?:fighter_screen|screen)\.(?:h|cpp|py)$/, 'fighter-select'],
  [/^(?:game|tests)\/presentation\/host_files\.h$/, 'te-outfits'],
  [/^(?:game|tests)\/presentation\/outfits\.(?:h|cpp)$/, 'costume-selection'],
  [/^(?:tools|tests)\/presentation\/(?:test_)?(?:roster|recolor|outfits)\.py$/, 'content-audit'],
  [/^(?:tools|tests)\/presentation\/(?:test_)?(?:portraits|textures)\.py$/, 'portrait-art'],
  [/^(?:game|tests)\/presentation\/stages\.(?:h|cpp)$/, 'stage-select'],
  // Targeted test implementations only. Generic release audits, selection
  // models and seed-restore runners do not establish work on either gate.
  [/^tests\/(?:modes|release)\/(?:test_)?legal_stages\.(?:cpp|py)$/, 'legal-stages'],
  [/^tests\/(?:modes|release)\/(?:test_)?platform_regression\.(?:cpp|py)$/, 'platform-regression'],
  [/^(?:game|tests)\/(?:presentation|modes)\/(?:stage_files|stage_geometry)\.(?:h|cpp)$/, 'te-stages'],
  [/^(?:tools|tests)\/presentation\/(?:test_)?stages\.py$/, 'stage-collision'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/friendlies\.(?:h|cpp|py)$/, 'te-friendlies'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/practice\.(?:h|cpp|py)$/, 'te-training'],
  [/^(?:game|tests|tools)\/(?:presentation|modes)\/replays\.(?:h|cpp|py)$/, 'te-replays'],
  [/^(?:game|tests\/game)\/crouch\.(?:cpp|h)$/, 'crouch-cancel'],
  [/^(?:game|tests\/game)\/influence\.(?:cpp|h)$/, 'directional-influence'],
  [/^(?:game|tests\/game)\/l_cancel\.(?:cpp|h)$/, 'manual-l-cancel'],
  [/^(?:game|tests\/game)\/techniques\.(?:cpp|h)$/, 'gesture-fixture'],
  [/^tests\/session\/defense_rewind\.cpp$/, 'defense-rollback'],
  [/^host\/(?:early_input_rules|input_events|subframe)\.h$/, 'live-subframe'],
  [/^tests\/(?:netplay\/link_matrix|session\/subframe)\.cpp$/, 'live-subframe'],
  [/^tests\/rollback\/(?:input_window|rollback_trial)\.cpp$/, 'rewind-match'],
  [/^tests\/(?:session\/test_timing\.py|rollback\/(?:test_)?profile_replay\.(?:cpp|py))$/, 'rollback-budget'],
  [/^(?:runtime|tests)\/gfx\/vulkan_draw\.(?:cpp|h)$/, 'vulkan-output']
]
function named(title){
  if(typeof title!=='string')return []
  const text=title.toLowerCase().replace(/[-_]+/g,' ')
  if(/\b(?:tracker|docs?|documentation|handoff|tasklist|roadmap|dashboard|task list|progress update)\b/.test(text))return []
  return Object.keys(phrases).filter(id=>phrases[id].test(text) && !(id==='smash-di' && /\bautomatic sdi\b/.test(text)))
}
function targets(item){
  if(item.removedOnly)return []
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
    // A retarget or base update can change the diff without changing the head.
    // Keep older snapshots with no base only when both sides omit that field.
    const matches=items.filter(r=>r?.pr===true&&r.id===p.id&&(!r.closed||r.merged)&&
      p.head&&r.head===p.head&&(r.base??'')===(p.base??'')&&Date.parse(r.date)===Date.parse(p.date)&&
      Array.isArray(r.files)&&r.files.length)
    // Prefer a known additions list (even an empty one) over raw changed paths.
    const source=matches.find(r=>Array.isArray(r.implemented))||matches[0]
    const additions=new Set(Array.isArray(source?.implemented)?source.implemented:[])
    const files=source?.implemented==null?source?.files:source.files.filter(file=>additions.has(file))
    return {...p,files,removedOnly:files?.length===0}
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
      const topics=Array.isArray(r.topics)?r.topics.filter(t=>typeof t==='string' && t.length<=64).slice(0,20):[]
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
  // Specific implementation files can identify work before the first
  // reviewed receipt. A title alone cannot start an unreviewed check.
  const emerging=new Map()
  const credit=(item,points)=>{
    for(const id of targets(item)){
      published.set(id,Math.max(points,published.get(id)||0))
      if(item.files?.length&&item.head)emerging.set(id,Math.max(points+5,emerging.get(id)||0))
    }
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
    const state=report.results?.[id]?.state||'pending'
    if(state==='pending'&&check.kind!=='approval'){
      const value=emerging.get(id)||(machines.has(id)?10:0)
      if(value){signals[id]=value;units+=value}
      continue
    }
    if(state!=='active')continue
    signals[id]=25+(published.get(id)||0)+Math.min(3,machines.get(id)?.size||0)*10
    units+=signals[id]
  }
  return units
}
