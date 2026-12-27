import {DatabaseSync} from 'node:sqlite'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {onRequest} from './functions/api/logos.js'
import assert from 'node:assert/strict'
import {logos} from './logo-ids.mjs'
const db=new DatabaseSync(':memory:')
const create=()=>db.exec(readFileSync('logo-schema.sql','utf8'))
create()
const host='a'.repeat(64),origin='https://site.invalid'
const env={LOGO_HOST_HASH:createHash('sha256').update(host).digest('hex'),LOGO_VOTES:{
  prepare(sql){return {bind(...values){return {all(){return {results:db.prepare(sql).all(...values)}}}}}},
  batch(writes){return writes.map(x=>x.all())}
}}
export async function handle(request){return onRequest({env,request})}
async function call(cookie,body,expect=200,ref=origin){
 const r=await handle(new Request(origin+'/api/logos',{headers:{origin:ref,cookie,'Content-Type':'application/json','X-Logo-Picker':'1'},method:body?'POST':'GET',body:body?JSON.stringify(body):undefined}))
 assert.equal(r.status,expect)
 assert.match(r.headers.get('cache-control'),/no-store/)
 return {...await r.json(),cookie:r.headers.get('set-cookie')?.split(';')[0]||cookie}
}
const start=await call('')
assert.deepEqual(Object.keys(start.votes).sort(),['U12','U13'])
assert.ok(start.votes.U12.featured&&!start.votes.U12.saved)
for(const bad of [{vote:1,id:'bad'},{vote:1,id:'__proto__'},{id:'U13',vote:1,star:true},{id:'U13',star:'false'},{id:'U13',vote:2},{id:'U13',vote:false},{owner:true}])await call('',bad,400)
await call('',{host:'b'.repeat(64)},403)
await call('',{id:'U12',vote:1},403,'https://cross.invalid')
let a=await call('',{id:'14A-U',vote:1})
assert.ok(a.cookie.includes('__Host-')&&a.votes['14A-U'].mine===1)
await call(a.cookie,{id:'14A-U',vote:1})
let other=await call('',{id:'14A-U',vote:-1})
assert.deepEqual(other.votes['14A-U'],{up:1,down:1,mine:-1,featured:false,saved:false})
await call(a.cookie,{id:'14A-U',star:true})
assert.equal((await call(other.cookie)).votes['14A-U'].saved,false)
a=await call(a.cookie,{id:'14A-U',vote:-1})
assert.deepEqual(a.votes['14A-U'],{up:0,down:2,mine:-1,featured:false,saved:true})
const admin=await call('',{host})
assert.ok(admin.owner)
await call(admin.cookie,{id:'14A-L',star:true})
assert.equal((await call('')).votes['14A-L'].featured,true)
await call(admin.cookie,{id:'U13',star:false});create()
assert.ok(!(await call('')).votes.U13)
await call(admin.cookie,{id:'U13',star:true})
await call(admin.cookie,{id:'14A-L',star:false})
for(const who of [a,other]){await call(who.cookie,{id:'14A-U',vote:0});await call(who.cookie,{id:'14A-U',star:false})}
assert.deepEqual(await call(''),start)
assert.equal(logos.size,134)
console.log('PASS 134 IDs, separate ballots, change/retract, cookie scope, private stars, featured picks and idempotent migrations')
