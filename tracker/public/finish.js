import {titles,coveragePercent} from './finish.mjs'
const panes=['build','blocked','verify','approval']
const levels=['pass','partial','integration','earlier']
const route=(key,lead='')=>'#tests?work='+key+(lead?'&amp;lead='+lead:'')
const focus={
  'legacy-match':'Connect live fighter state',
  'vulkan-output':'Fix rematch rendering',
  'vanilla-match':'Play a full Vanilla match',
  'repeat-match':'Compare two full matches',
  'live-crossplay':'Check 4Glory compatibility'
}
export function renderFinish(root,plan,checks,escape,icon){
  const {bins,total,leads}=plan
  const names=new Map(checks.map(c=>[c.id,c.name]))
  const selected=root.querySelector('[aria-pressed="true"]')?.dataset.work
  const current=selected||panes.find(k=>bins[k].length)||'build'
  const share=coveragePercent(bins.covered.length,total)
  const html=`<div class="reach">
    <a class="reach-title" id="coverage-link" href="${route('covered')}"><span>Integration coverage ${icon('arrow')}</span>
      <strong>${share}<small>%</small></strong>
      <span>${bins.covered.length} of ${total} · Includes simulations</span></a>
    <div class="reach-stats">
      <p>Coverage includes passed checks, partial game tests and integrated simulations. A simulation can still need work in a live match. Only passed checks count toward verification.</p>
      <div class="reach-rail" aria-hidden="true">${levels.map(k=>`<i class="reach-${k}" style="flex:${bins[k].length}"></i>`).join('')}</div>
      <div class="reach-levels">${levels.map(k=>`<a class="reach-${k}" href="${route(k)}"><b>${bins[k].length}</b> ${titles[k]}</a>`).join('')}</div>
    </div></div>
    <div class="work-line"><h2>Remaining work</h2><span>${total-bins.pass.length} open · Grouped by next action</span></div>
    <div class="work-steps" role="group" aria-label="Choose the next action">${panes.map(k=>`<button data-work="${k}" aria-controls="work-next"><span>${escape(titles[k])}</span><strong>${bins[k].length}</strong></button>`).join('')}</div>
    <div id="work-next" aria-live="polite"></div>`
  const content=panes.map(k=>{
    const rows=['Hero','Seimy'].map(name=>{
      const ids=bins[k].filter(id=>leads.get(id)===name)
      if(!ids.length)return ''
      const id=ids[0]
      return `<div class="work-owner"><a href="${route(k,name)}" aria-label="${name}, ${ids.length} checks, ${escape(titles[k])}">${name} <b>${ids.length}</b></a>
        <a href="${route(k,name)}&amp;check=${id}">${escape(focus[id]||names.get(id))} ${icon('arrow')}</a></div>`
    }).join('')
    return rows?`${rows}<a class="work-list" href="${route(k)}">View all ${bins[k].length} ${icon('right')}</a>`:'<span>No checks waiting here.</span>'
  })
  const key=JSON.stringify([html,content])
  if(key===root.dataset.rendered)return
  const active=root.contains(document.activeElement)?document.activeElement:null
  const restore=active?.dataset.work||active?.getAttribute('href')
  root.innerHTML=html
  root.hidden=false
  root.dataset.rendered=key
  const pick=k=>{
    for(const btn of root.querySelectorAll('button[data-work]'))btn.setAttribute('aria-pressed',String(btn.dataset.work===k))
    root.querySelector('#work-next').innerHTML=content[panes.indexOf(k)]
  }
  pick(current)
  root.onclick=e=>{
    const btn=e.target.closest('button[data-work]')
    if(btn)pick(btn.dataset.work)
  }
  if(restore)Array.from(root.querySelectorAll('button,a')).find(el=>(el.dataset.work||el.getAttribute('href'))===restore)?.focus({preventScroll:true})
}
