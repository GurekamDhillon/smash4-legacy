// Independent examples. A game decides tumble from the hit after modifiers.
// A perpendicular unit input isolates the turn cap without modeling stick gates.
export function example(angle,turn,tumble,pulses,held,crouched) {
  if(!Number.isFinite(angle)||angle<25||angle>90||![-1,0,1].includes(turn)||
     !Number.isInteger(pulses)||pulses<0||pulses>4)throw RangeError('Input outside lab')
  return [18,0.17*180/Math.PI].map((limit,i)=>{
    const theta=angle+(i&&!tumble?0:turn*limit)
    const y=Math.cos(angle*Math.PI/180)*turn
    const speed=i&&tumble&&theta<65?1+(y>0?.095:.08)*y:1
    const knockback=crouched?(i?.85:2/3):1
    const sdi=pulses*(i?2:6),asdi=held?(i?1.33:3):0
    return {theta,speed,knockback,sdi,asdi}
  })
}
