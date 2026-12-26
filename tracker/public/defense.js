import {example} from './defense.mjs'
export function defense(el){
  el.innerHTML=`
    <div class="head"><div><p class="cap"><b class="speed">///</b> Gameplay research</p><h1>DI lab</h1></div><a class="action" href="#tests?stage=combat">Combat tests ↗</a></div>
    <div class="dintro"><strong>Same hit, two rule sets.</strong> Compare the proposed Melee rules with Smash 4 for Wii U. These are formula examples. Match tests are still open.</div>
    <article class="dlab">
      <div class="aim">
        <h2>Launch direction</h2>
        <label for="angle">Base angle <output id="angle-label"></output></label>
        <input type="range" id="angle" min="25" max="90" value="45" step="1">
        <fieldset><legend>Stick relative to launch</legend>
        <div id="steer"><button data-turn="-1">↻ Clockwise</button><button data-turn="0">Neutral</button><button data-turn="1" aria-pressed="true">↺ Counter</button></div></fieldset>
        <label><input type="checkbox" id="tumble" checked> Hit causes tumble</label>
        <p>Full perpendicular stick or neutral. Toggle tumble to see what happens to a light launcher.</p>
      </div>
      <div id="vector">
        <svg viewBox="0 0 410 238" role="img" aria-label="Two launch directions from a common origin">
          <defs><pattern id="grid" width="23" height="23" patternUnits="userSpaceOnUse"><path d="M23 0H0V23" stroke="#82a6fa" opacity=".19" fill="none"/></pattern></defs>
          <rect width="410" height="238" fill="url(#grid)"/>
          <path stroke="#8abfff" opacity=".5" fill="none" d="M32 210H391M101 210V9M101 31A179 179 0 0 1 280 210M101 97A113 113 0 0 1 214 210M101 166A44 44 0 0 1 145 210"/>
          <path id="neutral" stroke="white" stroke-dasharray="5 6" opacity=".75" fill="none"/>
          <g id="rays-di"></g>
          <circle cx="101" cy="210" r="6" fill="#fff"/>
          <text x="307" y="229">0°</text><text x="109" y="18">90°</text>
        </svg>
        <div class="readouts" aria-live="polite"></div>
      </div>
    </article>
    <div class="dlab lower">
      <div class="aim">
        <h2>During the hit</h2>
        <label for="pulses">Valid SDI flicks <output id="pulse-label"></output></label>
        <input type="range" id="pulses" min="0" max="4" step="1" value="2">
        <label><input type="checkbox" id="held" checked> Hold for ASDI at the end</label>
        <label><input type="checkbox" id="squat" checked> Already crouching at impact</label>
      </div>
      <div class="shifts"><div id="shifts"></div><p>Separate examples. Shifts use full inputs in the same direction, a 1× hit multiplier and enough freeze time. Crouch shows knockback from a base of 100. The arrow plot isolates launch direction.</p></div>
    </div>
    <div class="title"><h2>Defensive inputs</h2></div>
    <div class="guide">
      <div><b>01</b><h3>Crouch cancel</h3><p>Be crouched before contact. A late stick press cannot apply the reduction retroactively.</p></div>
      <div><b>02</b><h3>SDI</h3><p>Flick during hit freeze to move before launch. Try shifting out of a multi-hit attack.</p></div>
      <div><b>03</b><h3>ASDI</h3><p>Hold for a final shift. In Melee the C-stick can choose that shift while your main stick steers DI.</p></div>
      <div><b>04</b><h3>DI</h3><p>Steer the launch. Going out can escape a combo. A different direction may keep you alive near the edge.</p></div>
    </div>
    <div class="title"><h2>How the games differ</h2></div>
    <div class="matchups">
    ${[
      ['Smash 64','No launch DI','6 / none','≈67%','Strong SDI. No separate held shift.'],
      ['Melee','18° · includes light launches','6 / 3','66.7%','Squared stick response. A real landing can cut non-tumble hitstun short.'],
      ['Brawl','18° · tumble only','6 / 3','100%','Crouch shortens freeze. Hitboxes can scale shifts. Early hitstun escape changes the combo game.'],
      ['PM / Legacy TE','18° · includes light launches','Both enabled','66.7%','TE 2.5 restores squared DI, C-stick ASDI and grounded ASDI-down. Per-hit distances still need traces.'],
      ['Smash 4','9.74° · tumble only','2 / ≈1.33','85%','Vertical stick can also scale speed. Near-vertical launches are exempt.'],
      ['Ultimate','9.74° · tumble only','2 / restricted','85%','SDI pulses have a four-frame lockout and gain distance in long strings. Most hits have no ASDI.']
    ].map(([name,di,shift,kb,note])=>'<article><h3>'+name+'</h3><dl><dt>DI</dt><dd>'+di+'</dd><dt>SDI / ASDI</dt><dd>'+shift+'</dd><dt>Crouch KB</dt><dd>'+kb+'</dd></dl><p>'+note+'</p></article>').join('')}
    </div>
    <div class="dintro">Shifts are base in-game units. Crouch KB is the fraction of knockback received. Legacy TE evidence comes from the local 2.5 code list. The lab leaves collision, individual moves, hitstun and KO thresholds to match testing.</div>
    <div class="drefs"><strong>References</strong>
      <a href="https://github.com/doldecomp/melee/blob/80d9ed0001f2223d4f6efd61be093d1d489cd5fd/src/melee/ft/kinds/ftCommon/ftCo_Damage.c#L521-L585">Melee damage</a>
      <a href="https://www.ssbwiki.com/Directional_influence">DI &amp; LSI</a>
      <a href="https://www.ssbwiki.com/Smash_directional_influence">SDI &amp; ASDI</a>
      <a href="https://www.ssbwiki.com/Crouch_cancel">Crouching</a>
      <a href="https://www.ssbwiki.com/Project_M">Project M</a>
      <a href="https://unofficialsmashlegacy.weebly.com/legacy-te.html">Legacy TE</a>
    </div>`
  const $=s=>el.querySelector(s)
  let turn=1
  const colors=['#41ffda','#ffaf51'],names=['Melee target','Smash 4']
  const arrow=(theta,length)=>[101+length*Math.cos(theta*Math.PI/180),210-length*Math.sin(theta*Math.PI/180)]
  function render(){
    const angle=+$('#angle').value, pulses=+$('#pulses').value
    const output=example(angle,turn,$('#tumble').checked,pulses,$('#held').checked,$('#squat').checked)
    $('#angle-label').textContent=angle+'°'
    $('#pulse-label').textContent=pulses
    $('#neutral').setAttribute('d','M101,210L'+arrow(angle,202))
    $('#rays-di').innerHTML=output.map(({theta},i)=>{
      const [x,y]=arrow(theta,180-i*28)
      return '<g style="color:'+colors[i]+'"><path class="beam" d="M101,210L'+x+','+y+'" fill="none" stroke="currentColor" stroke-width="4"/><path transform="translate('+x+' '+y+') rotate('+ -theta+')" d="M9 0L-8 -7L-5 0L-8 7Z" fill="currentColor"/></g>'
    }).join('')
    $('.readouts').innerHTML=output.map(({theta,speed},i)=>'<div style="color:'+colors[i]+'">'+names[i]+'<strong>'+Number(theta.toFixed(2))+'°</strong><small>'+Number((speed*100).toFixed(1))+'% speed</small></div>').join('')
    $('#shifts').innerHTML=output.map(({sdi,asdi,knockback},i)=>'<div style="--cp:'+colors[i]+'"><b>'+names[i]+'</b><span>'+sdi+' SDI + '+asdi+' ASDI</span><div><i style="width:'+(sdi+asdi)*100/27+'%"></i></div><small>'+Number((100*knockback).toFixed(1))+' knockback</small></div>').join('')
  }
  $('#steer').onclick=e=>{
    if(!e.target.matches('button'))return
    turn=+e.target.dataset.turn
    for(const b of $('#steer').children)b.setAttribute('aria-pressed',String(b===e.target))
    render()
  }
  el.addEventListener('input',render)
  render()
}
