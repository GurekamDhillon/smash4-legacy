// Stage only reviewed artwork and design prompts. Never copy references, local HTML or source paths.
const fs=require('node:fs'),path=require('node:path'),{execFileSync}=require('node:child_process'),assert=require('node:assert/strict')
const input=path.resolve(process.argv[2]),dest=path.join(__dirname,'public','logo-art')
fs.mkdirSync(dest,{recursive:true})
const read=name=>fs.readFileSync(path.join(input,name),'utf8').replace(/^\ufeff/,'').replaceAll('\r','')
const rows=name=>JSON.parse(read(name+'.js').split(/^[^=]*=/)[1].trim().replace(/;$/,''))
const matches=rows('matches'),groups=rows('briefs'),collection=rows('collection')
const prompts=read('briefs.md').split(/^## /m).slice(1).map(p=>p.slice(p.indexOf('\n')).trim())
for(const section of read('prompts.md').split(/^## /m).slice(1)){
 const k=section.split('\n')[0].trim()
 collection.push([k,'initial']);prompts.push(section.slice(k.length).trim())
}
const themes={pairs:'Original series',locks:'Lock studies',legacy:'Flame series',editions:'Full title',studies:'Type studies',initial:'First drafts'}
const extras={ignition:'Ignition',cobalt:'Cobalt',freeform:'Freeform',crossstep:'Crossstep'}
// Publish only the set of prompts reviewed for this collection.
assert.equal(require('node:crypto').createHash('sha256').update(JSON.stringify(prompts)).digest('hex'),
 '54fb28684e9da78f95f207543934c35fc4ba171104274bedbf3dfc36fb192f9e')
let catalog=[]
for(let i=0;i<collection.length;i++){
 const [name,g]=collection[i];assert.match(name,/^[a-z0-9-]+$/);assert.ok(Object.hasOwn(themes,g))
 const [key,...rest]=name.split('-'),code=key.toUpperCase()
 const label=extras[name]||rest.map(x=>x.charAt(0).toUpperCase()+x.slice(1)).join(' ')
 const pair=['pairs','studies','editions'].includes(g)
 const src=path.join(input,g==='initial'?'':g,name+'.png')
 const bytes=fs.readFileSync(src),w=bytes.readUInt32BE(16),h=bytes.readUInt32BE(20)
 const original=path.join(dest,code+'.png'),thumb=path.join(dest,code+'.webp')
 if(!fs.existsSync(original)||!fs.readFileSync(original).equals(bytes)||!fs.existsSync(thumb)){
  fs.copyFileSync(src,original)
  execFileSync('ffmpeg',['-nostdin','-loglevel','error','-y','-threads','1','-filter_threads','1','-i',src,'-vf','scale=680:-2:flags=lanczos','-c:v','libwebp','-quality','86','-threads','1',thumb],{windowsHide:true})
 }
 let split=0.5
 if(pair){
  const a=execFileSync('ffmpeg',['-nostdin','-loglevel','error','-threads','1','-filter_threads','1','-i',thumb,'-vf','alphaextract','-pix_fmt','gray','-f','rawvideo','pipe:1'],{windowsHide:true,maxBuffer:4000000})
  const height=a.length/680,blank=[]
  for(let y=0;y<height;y++){let cnt=0;for(let x=0;x<680;x++)if(a[y*680+x]>80)cnt++;if(cnt<2)blank.push(y)}
  const middle=blank.filter(y=>Math.abs(y-height/2)<height*.105)
  if(middle.length){split=(middle[0]+middle.at(-1)+1)/2/height}else console.log('Check divider',code)
 }
 const match=matches.find(m=>m[2].split(' ').includes(code))||groups.find(m=>m[2].split(' ').includes(code))
 let brief=match?(match.length===5?match[3]+'. '+match[4]:match[1]+'. '+match[3]):'Explore a new identity for the PC port and the competitive mod.'
 if(['U14','U15','L01','L02'].includes(code))brief=({U14:'Keep the lock on the cyan tab. Enlarge the red 4 and carry the fire through the divider.',U15:'Keep the cyan keyhole O without the handle. Give the brushstroke the same detail as the fire.',L01:'Carry the keyhole version over to Legacy. Echo the cyan O with a cyan A.',L02:'Make a matching Legacy version of the left-tab design with the tournament lettering.'})[code]
 const prompt=prompts[i];assert.ok(prompt&&!/https?:|@|discord|[a-z]:\\/i.test(prompt))
 for(const [j,brand] of (pair?['Unlocked','Legacy']:g==='legacy'?['Legacy']:['freeform','crossstep'].includes(name)?['Concept']:['Unlocked']).entries()){
  const id=pair?code+'-'+brand[0]:code
  let y=pair&&j?split:0,height=pair?(j?1-split:split):1
  catalog.push({id,code,brand,label,group:themes[g],brief,pair,y,height,ratio:w/(h*height),prompt})
 }
}
const ids=catalog.map(c=>c.id)
assert.equal(new Set(ids).size,134)
for(const file of fs.readdirSync(dest))assert.ok(catalog.some(c=>[c.code+'.png',c.code+'.webp'].includes(file))||file==='catalog.json')
fs.writeFileSync(path.join(dest,'catalog.json'),JSON.stringify(catalog))
fs.writeFileSync(path.join(__dirname,'logo-ids.mjs'),'export const logos=new Set('+JSON.stringify(ids)+')\n')
console.log('Ready',ids.length,'candidates in',collection.length,'sheets')
