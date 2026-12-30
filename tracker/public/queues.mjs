// Ownership of remaining work is separate from historical credit and authorship.
export const leadFor=name=>name==='Hero'?'Hero':'Seimy'

export function queues(checks,assignments){
  const states=new Map(checks.map(c=>[c.id,c.state]))
  const lanes={}
  for(const [name,ids] of Object.entries(assignments)){
    const lane=lanes[leadFor(name)]??={groups:[],ids:new Set(),active:0,blocked:0}
    let count=0
    for(const id of ids){
      const state=states.get(id)
      if(state==='pass')continue
      lane.ids.add(id)
      count++
      if(state==='active')lane.active++
      if(state==='blocked')lane.blocked++
    }
    lane.groups.push({name,count})
  }
  return lanes
}
