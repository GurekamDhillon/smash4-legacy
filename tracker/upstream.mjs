// GitHub's 50-PR response includes the two repository objects on every
// record. Keep a separate limit for it so the fallback works without Relay.
export const repo='seiiimy/smash4-legacy'
// The updated sort defaults to oldest first. At 51 PRs the latest work
// disappeared from this fallback whenever Relay was slow to catch up.
export const pullsURL='https://api.github.com/repos/'+repo+'/pulls?state=all&sort=updated&direction=desc&per_page=50'
export async function read(url,fetcher=fetch,timeout=8000){
  const relay=url.startsWith('https://relay-duo.pages.dev/')
  const ttl=relay?15:60
  const r=await fetcher(url,{headers:{'User-Agent':'legacy-course','Accept':'application/json'},cf:{cacheEverything:true,cacheTtlByStatus:{'200-299':ttl,'400-599':-1}},signal:AbortSignal.timeout(timeout)})
  if(!r.ok)return null
  const text=await r.text()
  // Keep the evidence and timeline budget in sync with Relay's progressAt.
  // Both immutable heads and branch fallbacks carry the complete history.
  const report=/^https:\/\/raw\.githubusercontent\.com\/seiiimy\/smash4-legacy\/(?:[a-f0-9]{40}|refs\/heads\/(?:main|hero\/full-build))\/tracker\/public\/verified\.json$/.test(url)
  if(text.length>(relay||url===pullsURL||report?2000000:500000))return null
  return JSON.parse(text)
}
