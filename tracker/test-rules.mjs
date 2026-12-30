// Offline contract tests against the real course. Every result below is
// synthetic, stays in memory and is never read by the public tracker.
import assert from 'node:assert/strict'
import {teamScore} from './public/team-score.mjs'
import course from './public/course.json' with { type: 'json' }
import { fingerprint, score, gloryRelease } from './public/rules.mjs'

const criteria = course.stages.flatMap(stage => stage.checks)
const ids = criteria.map(c => c.id)
const fighters = course.stages.find(s => s.id === 'roster').checks.filter(c => c.id.startsWith('fighter-'))
assert.equal(criteria.length, 282)
assert.equal(new Set(ids).size, 282)
assert.equal(fighters.length, 58)
assert.equal(new Set(fighters.map(f => f.name)).size, 58)
const digest = await fingerprint(course)
assert.match(digest, /^[a-f0-9]{64}$/)
assert.equal(await fingerprint(structuredClone(course)), digest)

const at = '2025-01-01T10:00:00Z'
const signed = '2025-01-01T11:00:00Z'
const updated = '2025-01-01T12:00:00Z'
const revision = '0123456789abcdef0123456789abcdef01234567'
const previous = '76543210fedcba9876543210fedcba9876543210'
const finish = 'release-approval'
const empty = { version: 1, course: digest, updated, events: [], results: {} }
const trial = { frames: 10000, depth: 7, restores: 10000, differences: 0 }
const timing = {samples:10000, p50:5, p95:8, p99:10, max:11.99, at_or_over_12:0}
const receipt = {
  scope:'external-unverified', archive_supplied:true, task7_accepted:false, headless:{revision,build:'clang -O2'},
  straight_processes:2, straight_rows_each:10006, first_confirmed:32, last_confirmed:10031,
  confirmed:10000, depth:7, replayed_endpoints:10000, predicted_steps:70000,
  changed_draws:240, differences:0, load_plus_seven_ms:timing, all_windows_under_12_ms:true
}
const matchTrial = {...trial,scope:'real-pc-match',playable:true,players:2,completeBase:true,receipt}
const pair = { players: 2, frames: 600, desyncs: 0 }
const playable = { playable: true, frames: 600, pictures: 600, inputs: 100, runs: 2, differences: 0 }
const early = { provisional: 240, corrected: true }
const shootout={scope:'real-pc-match',revision,same_machine:true,target_met:true,
  results:['smash4pc','cemu','4glory-poyo','4glory-4xm'].flatMap((control,i)=>['cold','warm'].map(cache=>({
    control,cache,paired:14,target_met:true,same_rules:i!==3,profile:i===3?'legacy':'vanilla',
    p95_work_reduction:22,work_interval:[5,30],p99_present_reduction:0,p95_button_reduction:0
  })))}
const crossplay={revision,scope:'real-4glory',independent:true,version:'0.3.18',
  matchedProfiles:['vanilla','legacy','4xm-1.8.2'],backends:['native','cemu-poyo'],
  runtimes:2,roles:2,roomSizes:7,roomGames:56,rankedGames:8,unrankedGames:8,
  directGames:24,games:96,rematches:48,correctedGames:96,matchedReplays:96,
  profileRefusals:4,versionRefusals:4,desyncs:0}
const release={product:'4Glory',latestVersion:'0.3.19',minOnlineVersion:'0.3.18',installerRequiresAlpha:true}
assert.deepEqual(gloryRelease(release),{latest:'0.3.19',minimum:'0.3.18',alpha:true})
for(const bad of [null,{}, {...release,product:'clone'}, {...release,minOnlineVersion:'0.3.20'},
    {...release,latestVersion:'0.3.18<script>'},{...release,minOnlineVersion:18}])assert.equal(gloryRelease(bad),null)
const metrics = {
  'live-crossplay': {platformPairs:1,bothRoles:true,differences:0,crossplay},
  'candidate-review': {shootout},
  'generated-compile': { files: 1525, compiled: 1525, errors: 0, linked: true },
  'import-coverage': { requested: 841, resolved: 841, missing: 0 },
  'vanilla-match': playable, 'legacy-match': playable, 'first-match': playable, 'match-input': playable, 'repeat-match': playable,
  'rewind-windows': trial, 'rewind-linux': trial, 'rewind-match': matchTrial,
  'rollback-budget': { ...matchTrial, maxMs: 11.99, misses: 0 },
  'simulated-delay': { ...pair, delays: [0, 40, 80, 120] },
  'native-loopback': { ...pair, delays: [0, 40, 80, 120] },
  'simulated-loss': { ...pair, drops: 8, duplicates: 5, reordered: 2 },
  'early-input-off': { ...pair, provisional: 0 },
  'input-latency': {physical:true,matchedSetup:true,revision,referenceRevision:previous,
                    presses:30,muP95Us:16000,s4P95Us:16000},
  'early-input-fixture': { ...pair, ...early },
  'vanilla-direct': { corrections: 12, rematches: 1, stock: true, differences: 0 },
  'legacy-direct': { corrections: 12, rematches: 1, stock: false, differences: 0 },
  'live-rollback': { corrections: 5, differences: 0 },
  'live-subframe': { ...early, gainMs: 0.75 },
  'roster-catalog': { fighters: 58, minOutfits: 10, missing: 0 }
}
for (const ms of [0, 40, 80, 120]) metrics['online-' + ms + 'ms'] = { delayMs: ms }
for (const c of fighters) {
  metrics[c.id] = { outfits: 10, icons: 10, portraits: 10, moves: 40, failures: 0 }
}
function record({ id, kind }) {
  const network = kind === 'network' ? { ...pair, independent: true } : {}
  return {
    state: 'pass', kind, revision, at: id === finish ? signed : at,
    environment: kind === 'fixture' ? 'simulation' : kind === 'source' ? 'local' : 'target',
    proof: 'tests/tracker/' + id + '.md',
    review: kind === 'approval' ? 'Hero approved' : 'Fixture reviewer',
    note: 'Fabricated result for the offline scoring tests only.',
    metrics: { ...network, ...metrics[id] }
  }
}
const results = Object.fromEntries(criteria.map(c => [c.id, record(c)]))
const run = rows => score(course, { ...empty, results: rows }, digest)
// Synthetic demonstrations are only used to exercise the scoring boundary.
{
  const id='wavedash-left'
  const runs=['a','b'].map(v=>({revision,check:id,observed:true,frames:120,receipt:v.repeat(64)}))
  const demo={check:id,scope:'full-title',profile:'legacy',proofRevision:previous,completeBase:true,
    implemented:true,failures:0,observed:'Left slide after the first eligible dodge.',
    remaining:'Compare slide distance across the full roster.',runs}
  const row={state:'active',milestone:'demonstrated',at,revision,environment:'target',kind:'reference',
    review:'Fixture reviewer',proof:'docs/evidence/'+id+'.md',demo,note:'Synthetic in-memory record for scoring tests only.'}
  const check=(record,demoRevision=revision)=>score(course,{...empty,demoRevision,results:{[id]:record}},digest)
  const board=check(row)
  assert.equal(board.percent,0)
  assert.equal(board.totals.active,1)
  assert.throws(()=>check(row,previous))
  assert.throws(()=>run({[id]:row}))
  for(const patch of [{review:''},{kind:'match'},{environment:'simulation'},{proof:'wrong.md'},
                      {milestone:'partial'},{state:'pass'},{demo:null}])assert.throws(()=>check({...row,...patch}))
  for(const patch of [{scope:'fixture'},{check:'live-rollback'},{profile:'vanilla'},{proofRevision:0},
      {completeBase:false},{implemented:false},{failures:1},{remaining:''},{observed:''},
      {runs:[runs[0],runs[0]]},{runs:[]},...['observed','check','frames','receipt','revision'].map(field=>
      ({runs:[runs[0],{...runs[1],[field]:null}]}))]){
    assert.throws(()=>check({...row,demo:{...demo,...patch}}))
  }
  for(const other of ['rollback-budget','pilot-approval','live-crossplay','motion-harness','windows']){
    const record={...row,proof:'docs/evidence/'+other+'.md',kind:criteria.find(c=>c.id===other).kind,
      demo:{...demo,check:other,runs:runs.map(r=>({...r,check:other}))}}
    assert.throws(()=>score(course,{...empty,demoRevision:revision,results:{[other]:record}},digest))
  }
}
export const complete = { ...empty, results }
const passed = run(results)
assert.equal(passed.percent, 100)
const allDone=teamScore(passed,{},44)
assert.equal(allDone.percent,100)
assert.deepEqual(allDone.people.map(p=>p.points),[36,36,13,15])
assert.ok(teamScore(run(Object.fromEntries(Object.entries(results).filter(([id])=>id!==finish))),{},44).percent<100)
console.log('PASS one fully reviewed test revision reaches 100 percent only with final sign-off')
assert.equal(passed.totals.pass, 282)
assert.deepEqual(passed.checks.map(c => c.id), ids)
assert.ok(passed.checks.every(c => c.evidence.revision === revision))

// An invalid individual pass must fail on its own merits, even without a final review.
let refused = 0
function invalid(id, changes) {
  assert.ok(results[id], 'Unknown fixture ' + id)
  const row = { ...results[id], ...changes }
  assert.throws(() => run({ [id]: row }), /Incomplete evidence|Invalid result/, id + ' accepted ' + JSON.stringify(changes))
  ++refused
}
function wrong(id, changes) {
  invalid(id, { metrics: { ...results[id].metrics, ...changes } })
}

for(const key of Object.keys(crossplay)){
  wrong('live-crossplay',{crossplay:{...crossplay,[key]:null}})
}
for(const patch of [{scope:'simulation'},{version:'0.3.17'},{revision:previous},{roles:1},{correctedGames:95},
   {matchedProfiles:['vanilla']},{backends:['native','native']},{independent:false},{desyncs:1}]){
  wrong('live-crossplay',{crossplay:{...crossplay,...patch}})
}
for(const patch of [{crossplay:null},{bothRoles:false},{platformPairs:0},{differences:1}])wrong('live-crossplay',patch)
const start = run({})
assert.equal(start.percent, 0)
assert.equal(start.totals.pending, 282)
const partial = {
  'first-match': { ...results['first-match'], state: 'active' },
  'live-subframe': { ...results['live-subframe'], state: 'blocked' },
  'online-40ms': { ...results['online-40ms'], state: 'pending' },
  'live-rollback': { ...results['live-rollback'], state: 'failed' }
}
assert.deepEqual(run(partial).totals, { pass: 0, active: 1, blocked: 1, pending: criteria.length-3, failed: 1 })
assert.equal(run(partial).percent, 0)
assert.equal(run({ ...partial, 'driver-fixture': results['driver-fixture'] }).percent, Math.floor(1000/criteria.length)/10)
assert.equal(score(course, {
  ...empty, events: [{ at, name: 'Milestone', id: 'first-match', note: 'An update alone is worth no credit.' }]
}, digest).percent, 0)
invalid('first-match', { state: 'partial' })
for(const patch of [{scope:'startup'},{same_machine:false},{revision:previous},{results:shootout.results.slice(1)},
  {results:[...shootout.results,shootout.results[0]]}]){
  wrong('candidate-review',{shootout:{...shootout,...patch}})
}
for(const patch of [{paired:13},{p95_work_reduction:19.9},{work_interval:[0,30]},
  {p99_present_reduction:-1},{p95_button_reduction:-1},{profile:'legacy'},{cache:'warm'}]){
  const altered=structuredClone(shootout)
  Object.assign(altered.results[0],patch)
  wrong('candidate-review',{shootout:altered})
}
for (const id of ids) {
  invalid(id, { proof: undefined })
  invalid(id, { review: '' })
}
for (const proof of [
  '/tmp/test', '../outside', 'private/trace', 'https://example.com', '', '.', 'private',
  'PRIVATE/trace', './private/trace', 'tests/Private/trace', 'tests//trace', 'tests/./trace',
  'tests/', 'tests\\trace', 'tests/..%2ftrace', 'tests/../trace', '.git/config', 'C:/trace'
]) {
  invalid('first-match', { proof })
}
invalid('first-match', { kind: 'fixture' })
invalid('first-match', { revision: 'abc123' })
invalid('first-match', { at: '2025-01-01T12:01:00Z' })
wrong('generated-compile', { linked: false })
wrong('generated-compile', { compiled: 1524 })
wrong('import-coverage', { missing: 1 })
wrong('first-match', { playable: false })
wrong('match-input', { inputs: 0 })
wrong('repeat-match', { runs: 1 })
wrong('repeat-match', { differences: 1 })

for (const c of criteria) {
  invalid(c.id, { environment: undefined })
  if (c.kind !== 'fixture') invalid(c.id, { environment: 'simulation' })
  if (['source', 'fixture'].includes(c.kind)) invalid(c.id, { environment: 'target' })
  if (['disc-stats', 'global-rules', 'parameter-table'].includes(c.id)) {
    assert.equal(run({ [c.id]: { ...results[c.id], environment: 'local' } }).totals.pass, 1)
  } else if (c.kind !== 'source') {
    invalid(c.id, { environment: 'local' })
  }
  if (c.kind === 'approval') invalid(c.id, { review: 'Approved by the test harness' })
  if (c.kind === 'network') {
    wrong(c.id, { players: 1 })
    wrong(c.id, { independent: false })
    wrong(c.id, { desyncs: 1 })
  }
}
for (const id of ['rewind-windows', 'rewind-linux', 'rewind-match', 'rollback-budget']) {
  wrong(id, { frames: 9999, restores: 9999 })
  wrong(id, { restores: 9999 })
  wrong(id, { depth: 6 })
  wrong(id, { differences: 1 })
}
invalid('rewind-match', {metrics: trial})
invalid('rollback-budget', {metrics: {...trial, maxMs: 11.99, misses: 0}})
for(const id of ['rewind-match','rollback-budget']){
  for(const changes of [{scope:'simulation'},{completeBase:false},{playable:false},{players:1},{receipt:null}])
    wrong(id,changes)
  for(const changes of [{scope:'synthetic'},{scope:'partial-title-diagnostic'},{diagnostic:'preview'},{archive_supplied:false},
      {headless:{...receipt.headless,revision:previous}},{straight_processes:1},{straight_rows_each:10000},
      {first_confirmed:-1},{last_confirmed:9999},{confirmed:9999},{depth:6},{replayed_endpoints:9999},
      {predicted_steps:69999},{differences:1},{changed_draws:0},{changed_draws:10001},{task7_accepted:true}])
    wrong(id,{receipt:{...receipt,...changes}})
}
for(const changes of [{samples:9999},{p50:0},{p95:null},{p99:7},{p99:NaN},{max:11},{at_or_over_12:1}])
  wrong('rollback-budget',{receipt:{...receipt,load_plus_seven_ms:{...timing,...changes}}})
wrong('rollback-budget',{receipt:{...receipt,all_windows_under_12_ms:false}})
wrong('rollback-budget',{receipt:{...receipt,headless:{revision,build:'clang generated-code-O0'}}})
wrong('rollback-budget',{maxMs:12,receipt:{...receipt,load_plus_seven_ms:{...timing,max:12}}})
wrong('rollback-budget', { maxMs: 12 })
wrong('rollback-budget', { maxMs: NaN })
wrong('rollback-budget', { misses: 1 })
for (const id of ['simulated-delay', 'native-loopback']) {
  wrong(id, { delays: '0,40,80,120' })
  wrong(id, { delays: [0, 40, 80, 120, 'other'] })
  wrong(id, { delays: undefined })
}
for (const ms of [0, 40, 80, 120]) {
  for (const id of ['simulated-delay', 'native-loopback']) {
    wrong(id, { delays: metrics[id].delays.filter(n => n !== ms) })
  }
  wrong('online-' + ms + 'ms', { delayMs: ms + 1 })
}
for (const field of ['drops', 'duplicates', 'reordered']) {
  wrong('simulated-loss', { [field]: undefined })
  wrong('simulated-loss', { [field]: 0 })
}
wrong('early-input-off', { provisional: 1 })
for(const bad of [{physical:false},{matchedSetup:false},{revision:previous},{referenceRevision:revision},
                  {presses:29},{s4P95Us:16001},{muP95Us:Infinity},{s4P95Us:0}])wrong('input-latency',bad)
wrong('live-rollback', { corrections: 0 })
wrong('live-rollback', { differences: 1 })
for (const id of ['early-input-fixture', 'live-subframe']) {
  wrong(id, { provisional: 0 })
  wrong(id, { corrected: false })
}
wrong('live-subframe', { gainMs: 0 })
wrong('live-subframe', { gainMs: Infinity })
wrong('roster-catalog', { fighters: 57 })
wrong('roster-catalog', { fighters: 59 })
wrong('roster-catalog', { minOutfits: 9 })
wrong('roster-catalog', { minOutfits: '10' })
wrong('roster-catalog', { missing: 1 })
invalid('roster-catalog', { metrics: undefined })
for (const c of fighters) {
  wrong(c.id, { outfits: 9, icons: 9, portraits: 9 })
  wrong(c.id, { icons: 9 })
  wrong(c.id, { portraits: 9 })
  wrong(c.id, { moves: 0 })
  wrong(c.id, { failures: 1 })
}

const draft = { ...results }
delete draft[finish]
assert.equal(run(draft).percent, Math.floor(1000*(criteria.length-1)/criteria.length)/10)
for (const id of Object.keys(draft)) {
  const missing = { ...results }
  delete missing[id]
  assert.throws(() => run(missing), /Sign-off/, 'Signed with missing check ' + id)
  const stale = { ...results, [id]: { ...results[id], revision: previous } }
  if(id==='input-latency')stale[id].metrics={...results[id].metrics,revision:previous,referenceRevision:revision}
  if(id==='rewind-match'||id==='rollback-budget')
    stale[id].metrics={...results[id].metrics,receipt:{...receipt,headless:{...receipt.headless,revision:previous}}}
  if(id==='live-crossplay')stale[id].metrics={...results[id].metrics,crossplay:{...crossplay,revision:previous}}
  if(id==='candidate-review')stale[id].metrics={shootout:{...shootout,revision:previous}}
  assert.throws(() => run(stale), /Sign-off/, 'Signed across revisions for ' + id)
}
wrong('vanilla-direct', {stock:false})
wrong('legacy-direct', {stock:true})
wrong('vanilla-direct', {rematches:0})
wrong('legacy-direct', {corrections:0})
for (const state of ['pending', 'active', 'failed', 'blocked']) {
  assert.throws(() => run({ ...results, 'live-rollback': { ...results['live-rollback'], state } }), /Sign-off/)
}
assert.throws(() => run({ ...results, [finish]: { ...results[finish], at: '2025-01-01T09:59:00Z' } }), /Sign-off/)
assert.throws(() => run({ ...results, typo: results['live-rollback'] }), /Unknown test/)
assert.throws(() => score(course, { ...complete, course: '0'.repeat(64) }, digest), /Results do not match/)
const edited = structuredClone(course)
edited.stages[0].checks[0].test += ' Additional criterion.'
const changed = await fingerprint(edited)
assert.notEqual(changed, digest)
assert.throws(() => score(edited, complete, changed), /Results do not match/)
assert.throws(() => score(edited, { ...complete, course: changed }, changed), /Unreviewed course/)
// Keep the count, evidence and approvals intact while substituting an unrelated
// check. Neither re-hashing the substitution nor reusing the old hash is valid.
for (const id of ['fighter-falco', 'fighter-mii-gunner', 'crouch-cancel', 'manual-l-cancel', 'defense-rollback', 'wavebounce', 'wavedash-left',
                  'dacus', 'auto-l-cancel', 'rewind-match', 'live-subframe']) {
  const swapped = structuredClone(course)
  const check = swapped.stages.flatMap(s => s.checks).find(c => c.id === id)
  check.id = id + '-substitute'
  const renamed = { ...results, [check.id]: results[id] }
  delete renamed[id]
  const key = await fingerprint(swapped)
  assert.notEqual(key, digest)
  for (const expected of [key, digest]) {
    const report = { ...complete, results: renamed, course: expected }
    assert.throws(() => score(swapped, report, expected), /Unreviewed course/, id)
  }
}
const duplicate = structuredClone(course)
duplicate.stages[0].checks[0].id = duplicate.stages[0].checks[1].id
const repeated = await fingerprint(duplicate)
assert.throws(() => score(duplicate, { ...empty, course: repeated }, repeated), /Invalid check/)
const short = structuredClone(course)
short.stages[7].checks.pop()
const shortened = await fingerprint(short)
assert.throws(() => score(short, { ...empty, course: shortened }, shortened), /Incomplete release criteria/)
assert.equal(run(results).percent, 100)
console.log('PASS scoring across 282 checks and 58 fighters, ' + refused +
            ' invalid pass records refused, 281 omissions and 281 stale builds blocked')
