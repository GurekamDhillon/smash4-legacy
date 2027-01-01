import {titles,batches} from './finish.mjs'
const panes=['build','verify','approval','blocked']
const route=(key,lead='')=>'#tests?work='+key+(lead?'&amp;lead='+lead:'')
const focus={
  'legacy-match':'Connect live fighter state',
  'vulkan-output':'Fix rematch rendering',
  'vanilla-match':'Play a full Vanilla match',
  'repeat-match':'Compare two full matches',
  'live-crossplay':'101% · Crossplay after core completion'
}
export function renderFinish(root,plan,checks,escape,icon,points){
  const {bins,total,leads}=plan
  const left=ids=>{
    const n=ids.reduce((sum,id)=>sum+points.get(id),0)
    return n>0&&n<0.005?'&lt;0.01':n.toFixed(2)
  }
  const names=new Map(checks.map(c=>[c.id,c.name]))
  const selected=root.querySelector('[aria-pressed="true"]')?.dataset.work
  const current=selected||panes.find(k=>bins[k].length)||'build'
  const html=`<div class="work-line"><h2>Remaining work</h2><span>${total-bins.pass.length} open · ${bins.pass.length} verified</span></div>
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
    if(!rows)return '<span>No checks waiting here.</span>'
    const cards=k==='build'?Object.entries(batches).map(([key,[title,task]])=>{
      const ids=plan.groups[key]
      if(!ids.length)return ''
      const lead=leads.get(ids[0])
      return `<a class="batch" data-lead="${lead}" href="${route(k,lead)}&amp;batch=${key}"><span>${lead} · ${ids.length} open ${icon('arrow')}</span><strong>${escape(title)}</strong><small>${escape(task)}</small><b class="batch-points">≈ ${left(ids)} pts left</b></a>`
    }).join(''):''
    return `${rows}<a class="work-list" href="${route(k)}">View all ${bins[k].length} ${icon('right')}</a><span class="work-value">≈ ${left(bins[k])} project points left · Based on remaining evidence</span>${cards?'<div class="work-batches">'+cards+'</div>':''}`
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
