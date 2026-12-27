import {logos} from '../../logo-ids.mjs'
const cookie='__Host-smash-art'
const valid=v=>typeof v==='string'&&/^[a-f0-9]{64}$/.test(v)
const hex=bytes=>Array.from(bytes,x=>x.toString(16).padStart(2,'0')).join('')
const digest=async token=>hex(new Uint8Array(await crypto.subtle.digest('SHA-256',new TextEncoder().encode(token))))
const stats="SELECT design, sum(vote=1) AS up, sum(vote=-1) AS down, max(voter='hero' AND star=1) AS featured, max(CASE WHEN voter=? THEN vote END) AS mine, max(CASE WHEN voter=? THEN star END) AS saved FROM ballot GROUP BY design"
export async function onRequest({env,request}){
 const headers={'Cache-Control':'private, no-store','Vary':'Cookie','X-Content-Type-Options':'nosniff'}
 const respond=(object,status=200)=>Response.json(object,{headers,status})
 const fail=status=>respond({error:'Ballot unavailable'},status)
 if(!['GET','POST'].includes(request.method))return fail(405)
 if(!env.LOGO_VOTES)return fail(503)
 const h=request.headers,url=new URL(request.url)
 const stored=(h.get('cookie')||'').split(/;\s*/).find(c=>c.startsWith(cookie+'='))?.slice(cookie.length+1)
 let key=valid(stored)?stored:null,action=null
 if(request.method==='POST'){
  if(h.get('origin')!==url.origin||h.get('content-type')?.split(';')[0]!=='application/json'||h.get('x-logo-picker')!=='1')return fail(403)
  if(Number(h.get('content-length'))>384)return fail(413)
  try{
   const text=await request.text()
   if(text.length>384)return fail(413)
   const body=JSON.parse(text)
   if(!body||Array.isArray(body)||typeof body!=='object')return fail(400)
   if(valid(body.host)&&Object.keys(body).length===1){
    if(!valid(env.LOGO_HOST_HASH)||await digest(body.host)!==env.LOGO_HOST_HASH)return fail(403)
    key=body.host
   }else{
    if(!logos.has(body.id)||Object.keys(body).length!==2)return fail(400)
    if(!([-1,0,1].includes(body.vote)||typeof body.star==='boolean'))return fail(400)
    action=body
    if(!key)key=hex(crypto.getRandomValues(new Uint8Array(32)))
   }
  }catch{return fail(400)}
 }
 const hash=key?await digest(key):''
 const owner=valid(hash)&&hash===env.LOGO_HOST_HASH
 const voter=owner?'hero':hash
 const db=env.LOGO_VOTES
 try{
  const query=db.prepare(stats).bind(voter,voter)
  let rows
  if(action){
   const col=Object.hasOwn(action,'vote')?'vote':'star'
   const value=Number(action[col])
   const write=db.prepare('INSERT INTO ballot (voter,design,'+col+') VALUES (?,?,?) ON CONFLICT(voter,design) DO UPDATE SET '+col+'=excluded.'+col).bind(voter,action.id,value)
   const remove=db.prepare('DELETE FROM ballot WHERE voter=? AND design=? AND vote=0 AND star=0').bind(voter,action.id)
   const out=await db.batch([write,remove,query])
   rows=out[2].results
  }else rows=(await query.all()).results
  if(key&&key!==stored)headers['Set-Cookie']=cookie+'='+key+'; HttpOnly; Secure; SameSite=Lax; Max-Age=31536000; Path=/'
  const votes={}
  for(const {design,up,down,featured,mine,saved} of rows){
   if(logos.has(design))votes[design]={up,down,featured:!!featured,mine:mine||0,saved:!!saved}
  }
  return respond({owner,votes})
 }catch{return fail(503)}
}
