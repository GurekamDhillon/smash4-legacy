import icons from './icons.js'

const rev = 'f87d483d8d40fa1011202d0799b5995642292d11'
const repo = 'seiiimy/smash4-legacy'
const base = 'https://raw.githubusercontent.com/' + repo + '/' + rev + '/mod/menus/'
const source = 'https://github.com/' + repo + '/tree/' + rev + '/mod/menus/layers/'
// These are the exported v9 plates, not imported game screens. Pick one state
// of each control. Both the explicit list and layout.json must permit a layer.
const designs = [
  {
    board: 'main-menu', name: 'Main menu',
    caption: 'The Smash and Online buttons sit over the original v9 backdrop. Several smaller buttons are absent from the public design.',
    layers: 'background frame title-bar smash-button-plain online-button small-buttons-base help-button description-text logo-small button-hints'
  },
  {
    board: 'character-select', name: 'Character select',
    caption: 'Player one has the red cursor and the CPU has Random. Empty slots show the layout without fighter portraits.',
    layers: 'background top-frame-and-back mode-plate rule-bar cell-empty cell-random cell-frame-cpu cell-selected-p1 token-p1 token-cpu logo-energy-back logo bottom-bar panel-p1-empty panel-p1-label panel-cpu-random slot-none-p2 slot-none-p3 button-hints'
  },
  {
    board: 'stage-select', name: 'Stage select',
    caption: 'Random is selected on the Normal form. The public design includes the preview and stage frames without the stage images.',
    layers: 'background top-frame-and-back title preview-frame-random logo vs-card-p1-empty vs-card-cpu-random vs-text form-title form-normal-on form-omega-off form-music-off grid-plate thumb-frame bottom-bar tab-extra tab-normal tab-custom tab-random-selected cursor-emblem next-page-arrow button-hints'
  }
].map(item => ({...item, date:'2026-12-25', href:source + item.board}))

let layout
function loadLayout() {
  if (!layout) layout = fetch(base + 'layers/layout.json', {credentials:'omit'})
    .then(response => {
      if (!response.ok) throw Error('Layout unavailable')
      return response.json()
    }).catch(error => { layout = null; throw error })
  return layout
}
function image(url) {
  const img = new Image()
  img.decoding = 'async'
  img.src = url
  return img.decode().then(() => img)
}

// layout.json records the first empty slot once. Repeat it with the original
// v9 spacing (menus_v9.py, css and sss). Random has its own exported position.
function place(name, draw) {
  if (name === 'cell-empty') {
    for (let i=0; i<56; i++) draw(86*(i%12) + (i>=48 ? 129 : 0), 71*Math.floor(i/12))
  } else if (name === 'thumb-frame') {
    for (let i=0; i<40; i++) draw(112*(i%10), 75*Math.floor(i/10))
  } else draw(0,0)
}
async function render(item) {
  if (!item.board) return image(item.href)
  const {assets,design_size:[w,h],png_scale} = await loadLayout()
  const layers = await Promise.all(item.layers.split(' ').map(async name => {
    const box = assets[item.board][name]
    if (!box || box.in_repo === false || box.file !== 'layers/'+item.board+'/'+name+'.png') throw Error('Invalid layer')
    return {name,box,img:await image(base + box.file)}
  }))
  const canvas = document.createElement('canvas')
  canvas.width = Math.round(w * png_scale)
  canvas.height = Math.round(h * png_scale)
  const ctx = canvas.getContext('2d')
  ctx.scale(canvas.width / w, canvas.height / h)
  for (const {name,box,img} of layers) {
    place(name,(dx,dy) => ctx.drawImage(img,box.x+dx,box.y+dy,box.w,box.h))
  }
  return canvas
}

const symbol = name => '<svg aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">' + ({
  compare:'<rect x="2" y="4" width="8" height="16" rx="2"/><rect x="14" y="4" width="8" height="16" rx="2"/>',
  expand:'<path d="M4 9V4h5m6 0h5v5M4 15v5h5m6 0h5v-5"/>',
  zoom:'<circle cx="10" cy="10" r="7"/><path d="m15 15 6 6M7 10h6m-3-3v6"/>',
  fit:'<path d="M9 4v5H4m16 0h-5V4M4 15h5v5m6 0v-5h5"/>'
}[name] || icons[name]) + '</svg>'
const pad = n => String(n).padStart(2,'0')
const dateFormat = new Intl.DateTimeFormat('en-US',{month:'short',day:'numeric',year:'numeric',timeZone:'UTC'})

function element(tag,css,text) {
  const el = document.createElement(tag)
  el.className = css
  if (text) el.textContent = text
  return el
}
function button(css,label,icon,onClick,text='') {
  const el = element('button',css)
  el.type = 'button'
  el.setAttribute('aria-label',label)
  el.title = label
  el.innerHTML = symbol(icon)
  if (text) el.append(text)
  el.onclick = onClick
  return el
}
function metadata(item) {
  const line = element('div','wg-meta')
  const date = new Date(item.date)
  line.append(element('span',item.board ? 'wg-art' : 'wg-capture',item.board ? 'Design v9' : 'Test capture'))
  if (Number.isFinite(date.getTime())) line.append(element('time','',dateFormat.format(date)))
  return line
}
function navigate(el,step) {
  el.addEventListener('keydown',e => {
    if (!['ArrowLeft','ArrowRight'].includes(e.key) || el.querySelector('.wg-zoomed')) return
    e.preventDefault()
    step(e.key === 'ArrowLeft' ? -1 : 1)
  })
}
function swipe(el,step) {
  let start
  el.ontouchstart = e => { start = e.touches.length === 1 ? e.touches[0] : null }
  el.ontouchend = e => {
    if (!start || el.classList.contains('wg-zoomed')) return
    const dx = e.changedTouches[0].clientX-start.clientX
    const dy = e.changedTouches[0].clientY-start.clientY
    if (Math.abs(dx)>50 && Math.abs(dx)>Math.abs(dy)*1.5) step(dx<0 ? 1 : -1)
  }
}

export function gallery(container,shots=[]) {
  const items = [...designs]
  for (const {src,name,caption,date} of shots) {
    const url = new URL(src,location.href)
    if (url.origin === location.origin && url.protocol === location.protocol) items.push({href:url.href,name,caption,date})
  }
  const count = items.length
  let current = 0
  const pictures = new Map()
  // Defer the full-resolution PNGs until the gallery is near the viewport.
  // Each source is decoded once, even when a preview and viewer are open.
  const observer = new IntersectionObserver(entries => {
    for (const {target,isIntersecting} of entries) {
      if (!isIntersecting) continue
      observer.unobserve(target)
      paint(target)
    }
  },{rootMargin:'200px'})
  function picture(index,thumb=false) {
    const frame = element('span','wg-picture')
    frame.dataset.index = index
    frame.dataset.thumb = String(thumb)
    frame.setAttribute('aria-hidden','true')
    frame.textContent = thumb ? pad(index+1) : 'Loading image…'
    observer.observe(frame)
    return frame
  }
  async function paint(frame) {
    const item = items[Number(frame.dataset.index)]
    const thumb = frame.dataset.thumb === 'true'
    if (!pictures.has(item)) pictures.set(item,render(item).catch(err => { pictures.delete(item); throw err }))
    try {
      const img = await pictures.get(item)
      if (!frame.isConnected) return
      if (thumb) {
        const canvas = element('canvas','')
        canvas.width = 256
        canvas.height = Math.round(256*(img.naturalHeight || img.height)/(img.naturalWidth || img.width))
        canvas.getContext('2d').drawImage(img,0,0,canvas.width,canvas.height)
        frame.replaceChildren(canvas)
      } else {
        // The native modal makes the inline view inert. Move the full-size
        // image to the viewer and return it on close instead of cloning it.
        frame.replaceChildren(img)
      }
    } catch {
      frame.classList.add('wg-unavailable')
      frame.textContent = thumb ? pad(Number(frame.dataset.index)+1) : 'Image unavailable. Open the source or retry.'
    }
  }
  const prevNext = step => {
    const pager = element('div','wg-pager')
    pager.append(button('wg-prev','Previous image','right',()=>step(-1)),button('','Next image','right',()=>step(1)))
    return pager
  }
  const heading = element('div','title')
  heading.append(element('h2','','Work gallery'),button('action','Compare images','compare',()=>open(true),'Compare'))
  const body = element('div','wg-body')
  const big = button('wg-main','Open image','expand',()=>open(false))
  const side = element('div','wg-side')
  const info = element('div','wg-info')
  info.setAttribute('aria-live','polite')
  const strip = element('div','wg-strip')
  if (count>3) strip.classList.add('wg-more')
  const pos = element('span','wg-count')
  const pager = prevNext(delta=>select(current+delta))
  pager.prepend(pos)
  items.forEach((item,i) => {
    const thumb = button('',item.name,'expand',()=>select(i))
    thumb.replaceChildren(picture(i,true))
    strip.append(thumb)
  })
  function select(index) {
    current = (index+count)%count
    const item = items[current]
    big.setAttribute('aria-label','Open '+item.name)
    big.title = 'Open '+item.name
    const last = big.querySelector('.wg-picture')
    if (last) { observer.unobserve(last); last.remove() }
    big.prepend(picture(current))
    const link = element('a','wg-link',item.board ? 'View design layers' : 'Open original')
    link.href = item.href
    link.rel = 'noopener'
    link.target = '_blank'
    link.insertAdjacentHTML('beforeend',symbol('external'))
    info.replaceChildren(metadata(item),element('h3','',item.name),element('p','',item.caption),link)
    pos.textContent = pad(current+1)+' / '+pad(count)
    for (const [i,thumb] of Array.from(strip.children).entries()) thumb.setAttribute('aria-pressed',String(i===current))
    const chosen = strip.children[current]
    strip.scrollLeft += chosen.getBoundingClientRect().left-strip.getBoundingClientRect().left-(strip.clientWidth-chosen.offsetWidth)/2
  }
  navigate(body,delta=>select(current+delta))
  swipe(big,delta=>select(current+delta))
  side.append(info,strip,pager)
  body.append(big,side)
  const note = 'Menu designs show the public art layers. Their in-game implementation is still unverified.'
  container.replaceChildren(heading,body,element('p','wg-note',note))
  select(0)

  function open(compare) {
    const modal = element('dialog','wg-viewer')
    modal.setAttribute('aria-label','Work gallery')
    const toolbar = element('div','wg-tools')
    const slides = element('div','wg-slides')
    const counter = element('span','wg-count')
    let anchor = current, candidate = current
    const toggle = button('wg-toggle','Compare images','compare',()=>{
      if (!compare) anchor=candidate
      compare=!compare
      show()
    },'Compare')
    const close = button('','Close gallery','close',()=>modal.close())
    function step(delta) {
      do { candidate=(candidate+delta+count)%count } while (compare && candidate===anchor)
      show()
    }
    function pane(index) {
      const item = items[index]
      const figure = element('figure','wg-pane')
      const window = element('div','wg-scroll')
      const zoom = button('wg-zoom','Zoom in','zoom',()=>{
        const enlarged = window.classList.toggle('wg-zoomed')
        zoom.innerHTML = symbol(enlarged ? 'fit' : 'zoom')
        zoom.title = enlarged ? 'Fit to screen' : 'Zoom in'
        zoom.setAttribute('aria-label',zoom.title)
        window.scrollLeft = (window.scrollWidth-window.clientWidth)/2
        window.scrollTop = (window.scrollHeight-window.clientHeight)/2
      })
      const view = picture(index)
      window.tabIndex = 0
      window.setAttribute('aria-label',item.name)
      window.append(view)
      window.onclick = () => zoom.click()
      swipe(window,step)
      const caption = element('figcaption','')
      caption.append(metadata(item),element('h3','',item.name),element('p','',item.caption))
      figure.append(window,zoom,caption)
      return figure
    }
    function show() {
      if (compare && candidate===anchor) candidate=(anchor+1)%count
      toggle.setAttribute('aria-pressed',String(compare))
      slides.querySelectorAll('.wg-picture').forEach(frame=>observer.unobserve(frame))
      slides.replaceChildren(...(compare ? [pane(anchor),pane(candidate)] : [pane(candidate)]))
      counter.textContent = pad(candidate+1)+' / '+pad(count)
    }
    toolbar.append(counter,prevNext(step),toggle,close)
    slides.setAttribute('aria-live','polite')
    modal.append(toolbar,slides)
    navigate(modal,step)
    modal.onclick = e => { if (e.target===modal) modal.close() }
    modal.onclose = () => {
      slides.querySelectorAll('.wg-picture').forEach(frame=>observer.unobserve(frame))
      modal.remove()
      select(compare ? anchor : candidate)
    }
    document.body.append(modal)
    show()
    modal.showModal()
    close.focus()
  }
}
