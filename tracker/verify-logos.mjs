import {chromium} from 'playwright'
import fs from 'node:fs'
import assert from 'node:assert/strict'
const live=process.argv.includes('--live'),url=live?'https://smash4-legacy.pages.dev':'https://site.invalid'
const {handle}=live?{}:await import('./test-logos.mjs')
const browser=await chromium.launch({channel:'msedge',headless:true,args:['--mute-audio','--disable-gpu','--disable-background-networking','--no-first-run']})
try{
 for(const width of [1390,390,320,820]){
  let p=await browser.newPage({viewport:{width,height:965},reducedMotion:width===820?'no-preference':'reduce'})
  const err=[];p.on('pageerror',e=>err.push(e.message));p.on('response',r=>{if(r.status()>=400)err.push(r.url()+' '+r.status())})
  if(!live)await p.route('**/*',async r=>{
   const q=r.request(),uri=new URL(q.url())
   if(uri.origin!==url)return r.abort()
   if(uri.pathname==='/api/logos'){
    const res=await handle(new Request(uri,{method:q.method(),headers:await q.allHeaders(),body:q.postData()||undefined}))
    return r.fulfill({status:res.status,headers:Object.fromEntries(res.headers.entries()),body:await res.text()})
   }
   return r.fulfill({...(uri.pathname.endsWith('.mjs')?{contentType:'text/javascript'}:{}),path:'public'+(uri.pathname==='/logos'?'/logos.html':uri.pathname)})
  })
  p.setDefaultTimeout(15000)
  await p.goto(url+'/logos')
  await p.locator('#live.online').waitFor()
  const check=async label=>{let s=await p.evaluate(()=>[document.documentElement.scrollWidth-innerWidth,...Array.from(document.querySelectorAll('#boards article')).map(c=>c.scrollWidth-c.clientWidth)]);if(Math.max(...s)>1)throw Error([width,label,s]);assert.deepEqual(err,[])}
  await p.evaluate(()=>Promise.all(Array.from(document.querySelectorAll('#boards img,#grid article:nth-child(-n+4) img')).map(i=>i.decode())))
  await check('initial')
  const dimensions=await p.evaluate(()=>[...document.querySelectorAll('#boards .art,#grid .art')].map(el=>[el.offsetWidth,el.offsetHeight]))
  console.log(width,dimensions[0],dimensions[2])
  assert(dimensions.every(([w,h])=>w>90&&h>22))
  await p.screenshot({path:'../private/site-tests/logos-'+width+'.png'})
  if(!live){
   const up=p.locator('#boards .up').first(),down=p.locator('#boards .down').first()
   for(const btn of [up,down,down]){let old=await btn.getAttribute('aria-pressed');await btn.click();await p.waitForFunction(([q,a])=>document.querySelector(q).getAttribute('aria-pressed')!==a,['#boards .'+(btn===up?'up':'down'),old])}
   await p.locator('#boards .star').first().click();await p.waitForFunction(()=>document.querySelector('#savedN').textContent==='1')
   await p.reload();await p.waitForFunction(()=>document.querySelector('#savedN').textContent==='1')
   await p.locator('#boards .star').first().click();await p.waitForFunction(()=>document.querySelector('#savedN').textContent==='0')
  }
  await p.locator('#wipe').click();await check('slider');assert(await p.locator('#slider .art').first().evaluate(e=>e.offsetWidth>150))
  await p.locator('#duel').click();await p.locator('#next').click()
  await p.locator('#boards .zoom').first().click();await p.locator('#detail[open]').waitFor()
  await p.locator('#close').click()
  await p.locator('#find').fill('14D-L');await p.locator('#grid .a').first().click()
  await check('side')
  if(!live&&width===1390){
   await p.goto(url+'/logos#host='+'a'.repeat(64));await p.waitForFunction(()=>document.querySelector('#voter').textContent.startsWith('Hero mode'))
   assert(!p.url().includes('host='))
   await p.locator('#boards .star').first().click()
   await p.waitForFunction(()=>document.querySelector('#savedN').textContent==='1')
   await p.locator('#boards .star').first().click()
   await p.waitForFunction(()=>document.querySelector('#savedN').textContent==='2')
   while(await p.locator('#more').isVisible())await p.locator('#more').click()
   assert.equal(await p.locator('#grid .card').count(),134)
   await p.evaluate(()=>Promise.all([...document.images].map(i=>{i.loading='eager';return i.decode()})))
  }
  console.log('PASS',width,'errors',err)
  await p.close()
 }
}finally{await browser.close()}
