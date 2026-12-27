// GitHub's 50-PR response includes the two repository objects on every
// record. Keep a separate limit for it so the fallback works without Relay.
export const repo='seiiimy/smash4-legacy'
export const pullsURL='https://api.github.com/repos/'+repo+'/pulls?state=all&sort=updated&per_page=50'
export async function read(url,fetcher=fetch){
  const relay=url.startsWith('https://relay-duo.pages.dev/')
  const r=await fetcher(url,{headers:{'User-Agent':'legacy-course','Accept':'application/json'},cf:{cacheEverything:true,cacheTtl:relay?15:60},signal:AbortSignal.timeout(8000)})
  if(!r.ok)return null
  const text=await r.text()
  if(text.length>(relay||url===pullsURL?2000000:500000))return null
  return JSON.parse(text)
}
