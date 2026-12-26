// Regenerate from a private, measured Windows run with `node tracker/reports.cjs`.
// Only the two aggregate views go in public/. No web server or live profile.
'use strict'
const fs = require('node:fs')
const path = require('node:path')
const assert = require('node:assert/strict')
const {chromium} = require('playwright')

const root = path.join(__dirname, 'public')
const file = path.join(__dirname, '../build/compat-check/summary-labelled.json')
const {scope, revision, replay, native_loopback: net} = JSON.parse(fs.readFileSync(file, 'utf8'))
const times = replay.load_plus_seven_ms
const comma = n => n.toLocaleString('en-US')
const ms = n => n.toFixed(4)
const timing = [times.p50, times.p95, times.p99, times.max]
const games = net.runs
const frames = games[0].frames
assert.equal(scope, 'synthetic; no real match acceptance')
assert.equal(revision, '49861c19897e2c09d39df89d330378c94cc927eb')
assert.equal(replay.depth, 7)
assert.equal(replay.confirmed, replay.replayed_endpoints)
assert.equal(times.samples, replay.replayed_endpoints)
assert.deepEqual(timing, [...timing].sort((a,b) => a-b))
assert(timing.every(n => Number.isFinite(n) && n > 0))
assert(times.p99 < 12 && times.max >= 12)
assert(Number.isSafeInteger(times.at_or_over_12) && times.at_or_over_12 > 0 && times.at_or_over_12 < times.samples)
assert.equal(net.player_frames, frames * games.length * 2)
assert.deepEqual(games.map(r => [r.delay, r.game, r.test]), [
  [0,1,'play'], [40,1,'play'], [80,1,'play'], [80,2,'play'], [120,1,'play'], [80,1,'noearly']
])
for (const r of games) {
  assert.equal(r.frames, frames)
  for (const pair of [r.samples, r.rewinds, r.stalls]) {
    assert.equal(pair.length, 2)
    assert(pair.every(n => Number.isSafeInteger(n) && n >= 0))
  }
  assert(r.samples.every(n => r.test === 'noearly' ? n === 0 : n > 0))
}
assert.equal(replay.differences, 0)
assert.equal(net.differences, 0)

function font(family, file, weight) {
  const data = fs.readFileSync(path.join(root, 'fonts', file+'.woff2')).toString('base64')
  return `@font-face{font-family:${family};font-weight:${weight};src:url(data:font/woff2;base64,${data}) format("woff2")}`
}
const css = `
${font('Manrope','manrope','200 800')}
${font('Oxanium','oxanium','200 800')}
${font('Plex','ibm-plex-mono','400')}
*{box-sizing:border-box}
:root{--cyan:#33f4ce;--blue:#71baff;--ink:#f5f9ff;--quiet:#afc2da;--line:#2a3e59;--amber:#ffc26b}
body{margin:0;color:var(--ink);font:650 22px/1.3 Manrope,sans-serif;background:#080f1d;
  background-image:radial-gradient(ellipse at 86% 0%,#17375e80,transparent 52%),linear-gradient(110deg,#0c1c32,#070e1b 42%)}
main{width:1440px;height:810px;padding:0 62px;position:relative}
header,.brand,.env,.intro,.stat,.legend,.key,.head,.limit{display:flex;align-items:center}
header{height:99px;border-bottom:1px solid var(--line);justify-content:space-between}
.brand{gap:13px;font:800 27px/1 Oxanium;letter-spacing:-1.2px}
.brand span{transform:skew(-8deg);margin-top:5px}
.brand svg{width:44px;height:44px}
b,.a{color:var(--cyan)}
.b{color:var(--blue)}
.env,.label,.key,.axis,.tablehead,.flag,.units{font:400 18px/1.3 Plex,monospace;letter-spacing:1px;text-transform:uppercase;color:var(--quiet)}
.env{gap:23px}
.env i{height:19px;border-right:1px solid #43546e}
.env span{color:var(--ink)}
.intro{height:182px;gap:56px}
.intro div:first-child{margin-right:auto}
h1,h2,p{margin:0}
h1{font:750 60px/1.15 Oxanium;letter-spacing:-2.3px}
p{color:var(--quiet);font-size:23px;margin-top:10px}
.stat{align-items:flex-start;flex-direction:column;gap:0}
.stat+.stat{padding-left:56px;border-left:1px solid var(--line)}
.stat strong{font:700 60px/1.05 Oxanium;letter-spacing:-2px}
.stat .label{margin-top:5px}
.panel{border:1px solid #314660;border-radius:20px;background:linear-gradient(110deg,#112138,#0d192d);box-shadow:0 10px 35px #02081633}
.head{justify-content:space-between;height:77px}
h2{font:700 30px/1.1 Manrope;letter-spacing:-.8px}
.network{padding:0 36px 12px}
.legend{gap:32px}
.key{gap:11px;color:var(--ink)}
.key i{width:24px;height:10px;background:currentColor;border-radius:2px}
.tablehead,.row{display:grid;grid-template-columns:206px 196px 1fr 180px;align-items:center}
.tablehead{height:45px;border-bottom:1px solid #354c67;font-size:17px}
.row{height:56px;font:600 23px/1.1 Manrope}
.row+.row{border-top:1px solid #21354e}
.delay{display:flex;align-items:center;gap:16px}
.delay small{font:400 16px Plex;color:var(--blue)}
.flag{font-size:18px;color:var(--ink)}
.flag.off{color:var(--quiet)}
.bars{display:grid;gap:3px}
.bar{display:flex;align-items:center;gap:12px;font:400 18px/1 Plex}
.bar i,.timebar i{height:10px;width:var(--w);border-radius:2px;background:currentColor}
.stalls{display:grid;grid-template-columns:60px 60px;gap:12px;font:400 23px/1 Plex}
.stalls span{text-align:center}
.stalls span.hot{color:var(--amber);font-weight:bold}
.stallhead{padding-left:11px}
.replay{display:grid;grid-template-columns:1.75fr 1fr;gap:25px}
.replay section{height:470px;padding:0 36px}
.replay .head{height:89px;border-bottom:1px solid var(--line)}
.tickrow,.time{display:grid;grid-template-columns:83px 1fr 155px;align-items:center}
.time{height:94px}
.percent{font:400 25px Plex}
.readout{text-align:right;font:400 23px Plex;color:var(--ink)}
.track{height:100%;display:flex;align-items:center;position:relative}
.tick{position:absolute;height:100%;border-left:1px dashed #465b74}
.axis{position:absolute;transform:translateX(-50%);font-size:17px;white-space:nowrap}
.tickrow .track{height:54px}
.timebar{position:relative;z-index:1;width:100%}
.timebar i{display:block;height:26px;border-radius:4px;background:linear-gradient(95deg,#32bfae,var(--cyan))}
.time:last-child i{background:linear-gradient(95deg,#468bdc,var(--blue))}
.head .units{font-size:16px}
.limit{color:var(--amber);gap:12px}
.limit svg{width:30px;height:30px}
.misses{font:700 98px/1 Oxanium;letter-spacing:-4px;color:var(--amber);margin:33px 0 0}
.threshold p{margin:1px 0 0;font-size:23px;color:var(--ink)}
.peak{border-top:1px solid #344961;margin-top:29px;padding-top:23px}
.peak strong{display:block;font:650 44px/1.25 Oxanium;letter-spacing:-1px;margin-top:5px}
.peak small{font-size:29px}
`
const mark = fs.readFileSync(path.join(root,'mark.svg'),'utf8')
function report(title, info, count, name, differences, panel) {
  return `<!DOCTYPE html><meta charset="utf-8"><style>${css}</style><main>
    <header><div class="brand">${mark}<span>SMASH 4 <b>LEGACY</b></span></div>
    <div class="env"><span>Synthetic game</span><i></i>Windows x64<i></i>${revision.slice(0,7)}</div></header>
    <div class="intro"><div><h1>${title}</h1><p>${info}</p></div>
    <div class="stat"><strong>${comma(count)}</strong><span class="label">${name}</span></div>
    <div class="stat"><strong class="a">${differences}</strong><span class="label">Differences</span></div></div>
    ${panel}</main>`
}

function network() {
  const max = Math.max(...games.flatMap(r => r.rewinds))
  const rows = games.map(r => `<div class="row">
    <div class="delay">${r.delay} ms${r.game === 2 ? '<small>Rematch</small>' : ''}</div>
    ${r.test === 'noearly' ? '<div class="flag off">Off</div>' : '<div class="flag">On</div>'}
    <div class="bars">${r.rewinds.map((n,i) => `<div class="bar ${i?'b':'a'}"><i style="--w:${87*n/max}%"></i>${n}</div>`).join('')}</div>
    <div class="stalls">${r.stalls.map((n,i) => `<span class="${n ? 'hot' : i?'b':'a'}">${n}</span>`).join('')}</div></div>`).join('')
  return report('Two-peer rollback', `ENet loopback · ${games.length} runs · ${frames} frames per peer per run`,
    net.player_frames, 'Player frames', net.differences,
    `<section class="panel network"><div class="head"><h2>Rewinds and stalls by client</h2>
    <div class="legend"><div class="key"><i class="a"></i>Client A</div><div class="key"><i class="b"></i>Client B</div></div></div>
    <div class="tablehead"><span>One-way delay</span><span>Early input</span><span>Rewinds</span><span class="stallhead">Stalls A / B</span></div>${rows}</section>`)
}

function rewind() {
  const upper = Math.ceil(times.p99)
  const ticks = Array.from({length:upper+1},(_,i)=>i)
  const positions = axis => ticks.map(i =>
    `<span class="${axis ? 'axis' : 'tick'}" style="left:${i*100/upper}%">${axis ? i : ''}</span>`).join('')
  const rows = ['p50','p95','p99'].map(k => `<div class="time"><span class="percent">${k.toUpperCase()}</span>
    <div class="track">${positions(false)}<div class="timebar"><i style="--w:${times[k]*100/upper}%"></i></div></div>
    <span class="readout">${ms(times[k])} ms</span></div>`).join('')
  return report('Seven-frame replay', 'Restore a snapshot and replay seven frames',
    replay.replayed_endpoints, 'Endpoints', replay.differences,
    `<div class="replay"><section class="panel">
      <div class="head"><h2>Replay time by percentile</h2><span class="units">Milliseconds</span></div>
      <div class="tickrow"><span></span><div class="track">${positions(true)}</div></div>${rows}
    </section><section class="panel threshold"><div class="head">
      <h2 class="limit"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="12" cy="13" r="9"/><path d="M12 8v5l3 2M10 1h4M19 6l2-2"/></svg>12 ms threshold</h2>
      </div><div class="misses">${comma(times.at_or_over_12)}</div>
      <p>replays at or above 12 ms</p><div class="peak"><span class="label">Slowest replay</span>
      <strong>${ms(times.max)} <small>ms</small></strong></div></section></div>`)
}

async function capture() {
  const dir = path.join(root,'shots')
  fs.mkdirSync(dir,{recursive:true})
  const browser = await chromium.launch({channel:'msedge',headless:true,
    args:['--mute-audio','--disable-background-networking','--disable-gpu','--no-first-run']})
  try {
    const page = await browser.newPage({offline:true,viewport:{width:1440,height:810},
      deviceScaleFactor:1,reducedMotion:'reduce',serviceWorkers:'block'})
    for (const view of [network,rewind]) {
      await page.setContent(view())
      const valid = await page.evaluate(async () => {
        await document.fonts.ready
        return [...document.fonts].filter(f=>f.status==='loaded').length===3 &&
          document.documentElement.scrollWidth===innerWidth &&
          document.documentElement.scrollHeight===innerHeight &&
          [...document.querySelectorAll('main *')].every(el=>{
            const r = el.getBoundingClientRect()
            return r.left >= 0 && r.right <= innerWidth && r.bottom <= innerHeight && r.top >= 0
          })
      })
      assert(valid, 'Check fonts and report layout for '+view.name)
      await page.screenshot({path:path.join(dir,view.name+'.png')})
      console.log('Captured',view.name,revision.slice(0,7))
    }
  } finally {
    await browser.close()
  }
}
capture().catch(err=>{console.error(err);process.exitCode=1})
