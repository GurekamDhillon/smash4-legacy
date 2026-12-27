// Only the display feed gets pre-merge commits. The shared estimator already
// reads the PR diff, so these rows cannot earn points a second time.
export function timelineCommits(integrated, pulls, items, incoming) {
  const seen = new Set(integrated.map(c=>c.sha))
  const heads = new Map(pulls.filter(p=>!p.merged && p.head).map(p=>[p.id,p.head]))
  const current = new Set(items.filter(p=>p?.pr===true && !p.closed && !p.merged &&
    Number.isSafeInteger(p.id) && p.id>0 && p.head && heads.get(p.id)===p.head).map(p=>p.id))
  const extra = []
  for(const c of Array.isArray(incoming)?incoming:[]){
    if(!current.has(c?.pr) || typeof c.id!=='string' || !/^[0-9a-f]{40}$/.test(c.id) ||
       seen.has(c.id) || typeof c.date!=='string' || !Number.isFinite(Date.parse(c.date)) ||
       typeof c.title!=='string' || !c.title.trim())continue
    seen.add(c.id)
    const author=typeof c.user==='string' && /^[a-z0-9-]{1,39}(?:\[bot\])?$/i.test(c.user)?c.user:'Contributor'
    extra.push({sha:c.id,at:new Date(c.date).toISOString(),author,pr:c.pr,
      title:c.title.split(/[\n\r]/,1)[0].slice(0,145),branch:'PR #'+c.pr,merge:c.merge===true})
  }
  return [...integrated,...extra].sort((a,b)=>Date.parse(b.at)-Date.parse(a.at))
}
