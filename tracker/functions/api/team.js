import {localRows,members} from '../../signals.mjs'
export async function snapshots(env){
  if(!env.STATUS)return null
  const read=prefix=>Promise.all(members.map(i=>env.STATUS.get(prefix+i,'json')))
  const [people,activity]=await Promise.all([read('user'),read('activity:')])
  return localRows(people,activity,Date.now())
}
export async function onRequestGet({env,request}){
  const reply=(body,status)=>Response.json(body,{status,headers:{'Cache-Control':'private,no-store','Vary':'Authorization','X-Content-Type-Options':'nosniff'}})
  const input=request.headers.get('Authorization')||''
  if(!/^Bearer [0-9a-f]{64}$/.test(input))return reply(null,401)
  const bytes=await crypto.subtle.digest('SHA-256',new TextEncoder().encode(input.slice(7)))
  const digest=Array.from(new Uint8Array(bytes),b=>b.toString(16).padStart(2,'0')).join('')
  if(!(env.VIEW_HASHES||'').split(',').includes(digest)){
    // Read only viewer digests. One unavailable registration cannot invalidate another.
    const registered=await Promise.all(['peace','t26'].map(async id=>{
      try {
        const entry=await env.STATUS.get('smash:'+id+':registration','json')
        return entry?.viewHash===digest
      } catch {return false}
    }))
    if(!registered.some(Boolean))return reply(null,401)
  }
  const rows=await snapshots(env).catch(()=>null)
  if(!rows)return reply(null,503)
  return reply({rows},200)
}
