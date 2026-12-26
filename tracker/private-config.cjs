// Local deployment helper. The Pages bundle never receives a Relay member credential.
// node tracker/private-config.cjs /path/to/relay /path/to/private-shortcuts
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto')
const hash=x=>crypto.createHash('sha256').update(x).digest('hex')
const home=path.resolve(process.argv[2]),out=path.resolve(process.argv[3])
if(out.startsWith(path.resolve(__dirname,'..')))throw Error('Keep shortcuts outside this repository')
const id=fs.readFileSync(path.join(home,'wrangler.toml'),'utf8').match(/^id\s*=\s*"([0-9a-f]{32})"/m)?.[1]
if(!id)throw Error('Expected the existing Relay Duo status namespace')
if(fs.existsSync(path.join(__dirname,'wrangler.toml'))||
   ['Hero','Seimy'].some(name=>fs.existsSync(path.join(out,'Legacy-'+name+'.url'))))
  throw Error('Existing deployment settings or shortcuts found. Keep those intact.')
const views=Array.from({length:2},()=>crypto.randomBytes(32).toString('hex'))
const config=['name = "smash4-legacy"','pages_build_output_dir = "./public"','compatibility_date = "2026-03-01"','[vars]','VIEW_HASHES = "'+views.map(hash).join(',')+'"','[[kv_namespaces]]','binding = "STATUS"','id = "'+id+'"',''].join('\n')
fs.writeFileSync(path.join(__dirname,'wrangler.toml'),config,{mode:0o600})
fs.mkdirSync(out,{recursive:true})
views.forEach((view,i)=>fs.writeFileSync(path.join(out,'Legacy-'+(i?'Seimy':'Hero')+'.url'),'[InternetShortcut]\r\nURL=https://smash4-legacy.pages.dev/#view='+view+'\r\n',{mode:0o600}))
console.log('Read-only view links created outside the checkout. Keep them private.')
