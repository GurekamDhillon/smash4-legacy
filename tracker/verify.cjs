// Run with Node.js and Playwright in a disposable headless profile.
const {chromium}=require('playwright')
const assert=require('node:assert/strict')
const fs=require('node:fs'), path=require('node:path')
const root=path.join(__dirname,'public')
const out=path.join(__dirname,'../private/site-tests')
const live=process.argv.includes('--live')
const scoreOnly=process.argv.includes('--score-only')
assert.ok(!scoreOnly||!live,'Score fixtures are local only')
const origin=live?'https://smash4-legacy.pages.dev':'https://local.invalid'
const report=JSON.parse(fs.readFileSync(path.join(root,'verified.json')))
const plan=JSON.parse(fs.readFileSync(path.join(root,'course.json')))
const total=plan.stages.flatMap(s=>s.checks).length
const expected=Object.values(report.results).filter(r=>r.state==='pass').length
;(async()=>{
 const {scoreModel}=await import('./public/refresh.mjs')
 fs.mkdirSync(out,{recursive:true})
 const browser=await chromium.launch({headless:true,...process.platform==='win32'?{channel:'msedge'}:{},args:['--mute-audio','--disable-background-networking','--use-angle=swiftshader','--enable-unsafe-swiftshader','--no-first-run']})
 try{
  for(const [w,h] of [[1440,1000],[390,844],[320,720],[800,960]]){
   const page=await browser.newPage({viewport:{width:w,height:h},reducedMotion:'reduce'})
   // Count submissions to the actual circuit canvas. A screenshot also
   // includes hovering links and focus rings, which can change while paused.
   await page.addInitScript(()=>{
    window.circuitDraws=0
    const gl=WebGL2RenderingContext.prototype, draw=gl.drawElementsInstanced
    gl.drawElementsInstanced=function(...args){
     if(this.canvas.closest('#course-view'))window.circuitDraws++
     return draw.apply(this,args)
    }
   })
   page.setDefaultTimeout(18000)
   let broken=false,failures=[],signals={},ticks=0,changes=[]
   // Simulate an already open page on an older valid report. No scores or
   // test receipts in production are changed by this local regression.
   const older=structuredClone(report)
   older.updated=new Date(Date.parse(report.updated)-60000).toISOString()
   older.results={}
   older.events=[]
   let response=scoreOnly?older:report
   const buildAt=Date.now()-60000
   if(scoreOnly)await page.addInitScript(()=>{
    const interval=window.setInterval
    // Accelerate only the automatic recovery test. Its test clock would
    // otherwise race the manual refresh button on slow or busy machines.
    window.setInterval=(fn,delay,...args)=>delay===30000
      ?interval((...a)=>{if(!window.manualChecks)fn(...a)},750,...args)
      :interval(fn,delay,...args)
   })
   page.on('pageerror',err=>failures.push(String(err)))
   if(!live)await page.route('**/*',async route=>{
    const url=new URL(route.request().url())
    if(url.origin!==origin){
     if(scoreOnly)return route.abort()
     if(['https://www.smashbros.com','https://raw.githubusercontent.com'].includes(url.origin))return route.continue()
     return route.abort()
    }
    if(url.pathname==='/api/progress'){
     ticks++
     const date=new Date(buildAt).toISOString()
     const pulls=scoreOnly?[26,27,32].map(id=>({pr:true,id,date,mergedAt:date,merged:true,user:'GurekamDhillon',ref:'test/screens',base:'main',title:'Test receipt '+id})):[]
     return route.fulfill({headers:{'x-fixture-tick':String(ticks)},json:{scoreModel,report:broken?{...report,course:'invalid'}:response,signals,commits:changes,pulls,prOnline:true,branchOnline:true,relay:true,buildStatus:{done:516,total:1564,state:'running',at:buildAt}}})
    }
    if(scoreOnly&&url.pathname==='/verified.json')return route.fulfill({json:older})
    const rel=url.pathname==='/'?'index.html':url.pathname.slice(1)
    const file=path.resolve(root,rel)
    if(!file.startsWith(root+path.sep)||!fs.existsSync(file))return route.fulfill({status:404})
    await route.fulfill({path:file,...rel.endsWith('mjs')?{contentType:'text/javascript'}:{}})
   })
   const fit=async()=>assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),'overflow '+w)
   await page.goto(origin+'/',{waitUntil:'domcontentloaded',timeout:40000})
   await page.waitForFunction(()=>!document.querySelector('#sync').disabled)
   await page.evaluate(async scoreOnly=>{await document.fonts.ready;if(!scoreOnly)await Promise.all([...document.querySelectorAll('.keyart img')].map(i=>i.decode()))},scoreOnly)
   console.log(w,await page.locator('#sync').innerText(),await page.locator('#score').innerText(),failures)
   const shot=async name=>page.screenshot({path:path.join(out,(live?'live-':'local-')+w+'-'+name+'.png'),animations:'disabled'})
   if(!scoreOnly)await shot('home')
   if(!live)assert.match(await page.locator('#build-status').innerText(),/516 \/ 1,564 steps/)
   assert.equal(await page.locator('#crew b').count(),4)
   assert.equal(await page.locator('#crew .work-hours u').count(),96)
   if(scoreOnly){
    const before=ticks
    const hero=page.locator('#crew strong').first()
    const initial=parseFloat(await hero.innerText())
    response=report
    changes=[{sha:'f'.repeat(40),at:new Date().toISOString(),title:'Subframe report received',author:'Hero88go',branch:'main'}]
    await page.waitForFunction(()=>document.querySelector('#live-strip span').textContent==='Subframe report received')
    assert.ok(ticks>before)
    assert.ok(parseFloat(await hero.innerText())>initial,'stale Hero score after automatic refresh')
    const team=page.locator('#team-pulse')
    assert.equal(await team.locator('.pulse-grid a').count(),4)
    assert.match(await team.innerText(),/3 merged/)
    assert.match(await team.locator('.pulse-grid a').nth(2).innerText(),/#32/)
    assert.equal(parseFloat(await team.locator('.pulse-grid strong').first().innerText()),parseFloat(await hero.innerText()))
    assert.ok(await team.evaluate(el=>el.scrollWidth<=el.clientWidth),'team activity overflow')
    const current=await hero.innerText(), fresh=ticks
    response=older
    // Ignore responses already in flight when the older fixture was selected.
    await page.waitForResponse(r=>r.url()===origin+'/api/progress'&&Number(r.headers()['x-fixture-tick'])>fresh)
    await page.waitForFunction(()=>!document.querySelector('#sync').disabled)
    assert.ok(ticks>fresh)
    await page.evaluate(()=>{window.manualChecks=true})
    assert.equal(await hero.innerText(),current,'older response replaced newer score')
    response=report
    assert.match(await page.locator('#crew .event-count').first().innerText(),/^1 GitHub event/)
   }
   assert.match(await page.locator('#crew').innerText(),/44% reported/)
   const points=await page.locator('#crew strong').allTextContents()
   const shown=Number(await page.locator('#meter').getAttribute('aria-valuenow'))
   const precise=await page.locator('#crew .point-precise').allTextContents()
   assert.equal(precise.length,4)
   const full=precise.reduce((n,v)=>n+Number(v),0)
   // Four displayed thousandths can be off by at most .002 in aggregate.
   assert.ok(shown<=full+.00201 && full<shown+.10201)
   if(!live){
     const {teamScore}=await import('./public/team-score.mjs')
     const {score,fingerprint}=await import('./public/rules.mjs')
     const data=JSON.parse(fs.readFileSync(path.join(root,'course.json'),'utf8'))
     const source=score(data,report,await fingerprint(data))
     const wanted=teamScore(source,signals,report.seimyOriginalPercent)
     assert.deepEqual(points.map(parseFloat),wanted.people.map(p=>p.points))
     assert.equal(shown,wanted.percent)
   }
   console.log('Team score',points,shown)
   const crewFit=async()=>{
    const overlaps=await page.locator('#crew>div').evaluateAll(cards=>cards.flatMap(card=>{
      const name=card.querySelector('b'),points=card.querySelector('strong')
      const a=name.getBoundingClientRect(),b=points.getBoundingClientRect(),c=card.getBoundingClientRect()
      const overlap=a.left<b.right&&a.right>b.left&&a.top<b.bottom&&a.bottom>b.top
      return overlap||name.scrollWidth>name.clientWidth+1||points.scrollWidth>points.clientWidth+1||
        a.left<c.left-1||b.right>c.right+1?[name.textContent]:[]
    }))
    assert.deepEqual(overlaps,[],'Name or score overlaps at '+w+'px: '+overlaps.join(', '))
   }
   await crewFit()
   if(scoreOnly){
    const finish=page.locator('#finish')
    await finish.waitFor()
    await finish.screenshot({path:path.join(out,'finish-'+w+'.png')})
    assert.ok(await finish.evaluate(el=>el.scrollWidth<=el.clientWidth+1),'remaining work overflow')
    const actions=finish.locator('.work-steps button')
    assert.deepEqual(await actions.evaluateAll(items=>items.map(el=>el.dataset.work)),['build','verify','approval','blocked'])
    const openCounts=(await actions.locator('strong').allTextContents()).map(Number)
    assert.equal(openCounts.reduce((a,b)=>a+b,0),total-expected)
    for(const i of [1,2,3,0]){
      await actions.nth(i).click()
      assert.equal(await actions.nth(i).getAttribute('aria-pressed'),'true')
      const counts=await finish.locator('#work-next .work-owner b').allTextContents()
      assert.equal(counts.reduce((sum,n)=>sum+Number(n),0),openCounts[i])
      if(openCounts[i])assert.match(await finish.locator('.work-value').innerText(),/\d+\.\d{2} project points left/)
      await fit()
    }
    assert.equal(await page.locator('#coverage-link').count(),0)
    const batch=finish.locator('a.batch').first()
    assert.match(await batch.locator('.batch-points').innerText(),/\d+\.\d{2} pts left/)
    const title=await batch.locator('strong').innerText()
    const size=Number((await batch.locator('span').textContent()).match(/\d+/)[0])
    await batch.click()
    await page.waitForFunction(name=>document.querySelector('#found').textContent.includes(name),title)
    assert.equal(await page.locator('#rows [data-id]').count(),size)
    await page.evaluate(()=>{location.hash='overview'})
    await finish.waitFor()
    const firstLead=finish.locator('.work-owner a').first()
    const firstCount=Number(await firstLead.locator('b').textContent())
    await firstLead.click()
    // The previous fighter batch contains the same Build now prefix.
    await page.waitForFunction(n=>document.querySelector('#found').textContent.endsWith(
      'Build now · '+n+' of '+n+' checks'),firstCount)
    assert.equal(await page.locator('#rows [data-id]').count(),firstCount)
    assert.equal(await page.locator('#rows [data-id]').first().getAttribute('data-id'),await finish.locator('.work-owner a').nth(1).evaluate(a=>new URLSearchParams(a.hash.split('?')[1]).get('check')))
    await page.evaluate(()=>{location.hash='overview'})
    await finish.waitFor()
    await page.evaluate(()=>{location.hash='crew'})
    await page.waitForFunction(()=>Math.abs(document.querySelector('#crew').getBoundingClientRect().top-100)<5)
    assert.deepEqual(await page.locator('#crew .pr-token').allTextContents(),['✓ #32','✓ #27','✓ #26'])
    assert.equal(await page.locator('#crew .pr-token').first().getAttribute('href'),'https://github.com/seiiimy/smash4-legacy/pull/32')
    await page.locator('#queue-jump').click()
    await page.waitForFunction(()=>Math.abs(document.querySelector('#team-live').getBoundingClientRect().top-100)<5)
    const pending=new Set()
    for(const lead of ['Hero','Seimy']){
      const queue=page.locator('#dispatch a[data-lead="'+lead+'"]')
      assert.ok(await queue.evaluate(el=>el.scrollWidth<=el.clientWidth),'queue overflow')
      const count=parseInt(await queue.locator('strong').textContent(),10)
      await queue.click()
      await page.waitForFunction(([name,n])=>document.querySelector('#found').textContent===name+' · Remaining · '+n+' of '+n+' checks',[lead,count])
      const ids=await page.locator('#rows [data-id]').evaluateAll(rows=>rows.map(row=>row.dataset.id))
      assert.equal(ids.length,count)
      for(const id of ids){
        assert.ok(!pending.has(id)&&report.results[id]?.state!=='pass')
        pending.add(id)
      }
      if(lead==='Seimy'){
        await page.locator('#query').fill('menu')
        assert.ok(new URL(page.url()).hash.includes('lead=Seimy'))
      }
      await fit()
      await page.evaluate(()=>{location.hash='overview'})
      await page.locator('#crew').waitFor()
    }
    assert.equal(pending.size,total-expected)
    const links=await page.locator('#crew .crew-checks').allTextContents()
    assert.equal(links.length,4)
    assert.equal(links.reduce((sum,s)=>sum+Number(s.match(/\/ (\d+) passed/)[1]),0),total)
    for(const name of ['Hero','Seimy','Peace','T26']){
      await page.locator('#crew .crew-checks[href$="='+name+'"]').click()
      const heading=name
      await page.waitForFunction(label=>document.querySelector('#found').textContent.startsWith(label+' · '),heading)
      await fit()
      const rows=page.locator('#rows [data-id]')
      assert.ok(await rows.count()>0)
      await rows.first().click()
      await page.locator('dialog .close').click()
      assert.ok(new URL(page.url()).hash.includes('owner='+name))
      await page.evaluate(()=>{location.hash='overview'})
      await page.locator('#crew').waitFor()
    }

    await fit()
    await page.locator('#basis').click()
    const breakdown=await page.locator('[data-score-detail]').innerText()
    assert.ok(breakdown.includes(shown.toFixed(1)+'%'))
    for(const name of ['Hero','Seimy','Peace','T26'])assert.ok(breakdown.includes(name))
    assert.match(breakdown,/points to (90|100)%|remaining checks|Final approval recorded/i)
    assert.match(await page.locator('#body').innerText(),/open or draft/i)
    await page.locator('dialog .close').click()
    await page.evaluate(()=>{
      window.rises=0
      document.querySelector('#major').addEventListener('animationstart',e=>{if(e.animationName==='score-rise')window.rises++})
    })
    const refresh=async level=>{
      signals=Object.fromEntries(Object.keys(report.results).map(id=>[id,level]))
      await page.locator('#sync').click()
      await page.waitForFunction(()=>!document.querySelector('#sync').disabled)
      await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve()))))
      await crewFit()
      return page.evaluate(()=>window.rises)
    }
    assert.equal(await refresh(70),0,'reduced motion')
    assert.ok(Number(await page.locator('#meter').getAttribute('aria-valuenow'))>shown)
    await page.emulateMedia({reducedMotion:'no-preference'})
    assert.equal(await refresh(25),0,'decrease')
    await refresh(70)
    await page.waitForFunction(()=>window.rises===1&&!document.querySelector('#hero').classList.contains('gained'))
    assert.equal(await refresh(70),1,'same score')
    const parts=await page.locator('#basis').innerText()
    const [,kept,recent]=parts.match(/([\d.]+) retained \+ ([\d.]+) activity points/i)
    const actual=Number(await page.locator('#meter').getAttribute('aria-valuenow'))
    assert.equal(+(Number(kept)+Number(recent)).toFixed(1),actual)
    const crew=await page.locator('#crew>div').evaluateAll(cards=>cards.map(c=>({
      total:parseFloat(c.querySelector('strong').innerText),
      raw:Number(c.querySelector('.point-precise').textContent),
      split:c.querySelector('.point-split')?.innerText
    })))
    assert.ok(crew.some(c=>c.split))
    for(const c of crew)if(c.split){
      const [,base,bonus]=c.split.match(/([\d.]+) retained · \+([\d.]+) from activity/i)
      assert.equal(+(Number(base)+Number(bonus)).toFixed(1),c.total)
    }
    // Point breakdown shows three decimals, so four cards can differ by 0.002.
    const exact=crew.reduce((sum,c)=>sum+c.raw,0)
    assert.ok(actual<=exact+.00201 && exact<actual+.10201)
    assert.deepEqual(failures,[])
    await page.close()
    console.log('PASS local score animation and crew layout',w)
    continue
   }
   await page.locator('a[href="#shootout"]').click()
   assert.ok(await page.locator('#bench-list article').count()>=4)
   await fit()
   await page.locator('a[href="#activity?feed=hero"]').click()
   await page.locator('#feeds [data-view="hero"][aria-pressed="true"]').waitFor()
   assert.match(await page.locator('#history').innerText(),/Hero tested 24 uneven network schedules/)
   for(const event of report.events.filter(e=>e.source&&e.author==='Hero')){
    const link=page.locator('#history a').filter({hasText:event.name}).first()
    assert.equal(await link.getAttribute('href'),'https://github.com/seiiimy/smash4-legacy/commit/'+event.source)
    assert.equal(await link.getAttribute('rel'),'noopener')
   }
   await fit()
   await page.locator('#history a[href*="check=live-subframe"]').first().click()
   await page.locator('#details[open]').waitFor()
   assert.match(await page.locator('#body').innerText(),/Partial title test/)
   await page.locator('dialog .close').click()
   await page.locator('nav a[href="#overview"]').click()
   assert.equal(await page.locator('#map a').count(),10)
   assert.equal(await page.locator('#summary .pass strong').textContent(),String(expected))
   assert.equal(await page.locator('#notice').isVisible(),false)
   await fit()
   assert.equal(await page.locator('#stops a').count(),10)
   await page.evaluate(()=>{location.hash='blockers'})
   await page.locator('#bottlenecks details[data-key="first-match"][open] p').first().waitFor()
   assert.equal(await page.locator('#bottlenecks details').count(),5)
   assert.match(await page.locator('#glory-status').textContent(),/Cemu-Poyo/)
   await fit()
   await page.locator('#blockers').screenshot({path:path.join(out,(live?'live-':'local-')+w+'-blockers.png')})
   await page.locator('#bottlenecks details[data-key="vanilla-match"] summary').click()
   await page.locator('#bottlenecks a[href*="check=vanilla-direct"]').click()
   await page.locator('#details[open]').waitFor()
   assert.match(await page.locator('#body').innerText(),/Vanilla/)
   await page.locator('dialog .close').click()
   await page.locator('nav a[href="#overview"]').click()
   assert.equal(await page.locator('#course-view canvas').isVisible(),false)
   if(w===1440||w===390||w===320){
    await page.locator('#arena').evaluate(el=>el.scrollIntoView({block:'center',behavior:'instant'}))
    await page.locator('#motion-toggle').click()
    await page.locator('#course-view.rendered canvas').waitFor({timeout:36000})
    await page.waitForFunction(()=>document.querySelector('#stops a').style.transform.length>0)
    const draws=()=>page.evaluate(()=>window.circuitDraws)
    const before=await draws()
    await page.waitForFunction(start=>window.circuitDraws>start+4,before)
    await page.locator('#stops a').nth(5).focus()
    assert.equal(await page.locator('#pit-cap').textContent(),'CP 06 / 10')
    assert.equal(await page.locator('#pit-name').innerText(),'Movement')
    await page.locator('#motion-toggle').click()
    assert.ok(await page.locator('#arena').evaluate(arena=>{
      const box=arena.getBoundingClientRect()
      return [...arena.querySelectorAll('#stops a span')].every(el=>{
        const l=el.getBoundingClientRect()
        return l.left>=box.left&&l.right<=box.right
      })
    }),'viewport clips a stop at '+w)
    assert.equal(await page.locator('#motion-toggle').getAttribute('aria-pressed'),'false')
    const stopped=await draws()
    await page.evaluate(()=>new Promise(done=>{
     let n=0
     function frame(){if(++n===10)done();else requestAnimationFrame(frame)}
     requestAnimationFrame(frame)
    }))
    assert.equal(await draws(),stopped,'track must pause')
    console.log('PASS WebGL motion and pause',w,stopped,'draws')
    await page.locator('#arena').screenshot({path:path.join(out,(live?'live-':'local-')+w+'-arena.png')})
    await page.locator('#stops a').nth(5).click()
    await page.getByText(plan.stages[5].checks.length+' of '+total+' checks',{exact:true}).waitFor()
   }
   await page.locator('nav a[href="#defense"]').click()
   await page.getByText('63°',{exact:true}).waitFor()
   await page.locator('#tumble').uncheck()
   await page.getByText('45°',{exact:true}).last().waitFor()
   assert.equal(await page.locator('.readouts strong').last().textContent(),'45°')
   await page.locator('#tumble').check()
   await page.locator('[data-turn="-1"]').click()
   assert.equal(await page.locator('.readouts strong').first().textContent(),'27°')
   await page.locator('[data-turn="1"]').click()
   await fit()
   await shot('di')
   await page.locator('nav a[href="#overview"]').click()
   await page.locator('.lap[href*="motion"]').click()
   await page.getByText(plan.stages[5].checks.length+' of '+total+' checks',{exact:true}).waitFor()
   await page.locator('#query').fill('wavebounce')
   await page.locator('[data-id="wavebounce"]').click()
   assert.match(await page.locator('#body').innerText(),/Pass criteria/)
   await page.locator('dialog .close').click()
   await page.locator('#reset').click()
   await page.locator('#status').selectOption('pass')
   assert.equal(await page.locator('#rows button').count(),expected)
   await page.locator('[data-id="simulated-delay"]').click()
   await page.locator('dialog a').waitFor()
   assert.match(await page.locator('#body').innerText(),/120 ms/)
   if(w>=390)await shot('detail')
   await page.locator('dialog .close').click()
   await fit()
   await page.locator('nav a[href="#activity"]').click()
   await page.locator('#history .entry').first().waitFor()
   await fit()
   await page.locator('nav a[href="#overview"]').click()
   await page.locator('#online').click()
   await page.locator('[data-id="live-subframe"]').waitFor()
   if(w>=390)await shot('tests')
   await fit()
   await page.locator('#tests .policy').click()
   assert.match(await page.locator('#body').innerText(),/100%/)
   await page.locator('dialog .close').click()
   if(!live){
    broken=true
    await page.locator('#sync').click()
    await page.locator('#notice').waitFor()
    assert.equal(await page.locator('#summary .pass strong').textContent(),String(expected))
    broken=false
    await page.locator('#sync').click()
    await page.locator('#notice').waitFor({state:'hidden'})
   }
   assert.deepEqual(failures,[])
   await page.close()
   console.log('PASS',w)
  }
 }finally{await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1})
