// Reads files out of a .wua (ZArchive) without loading it whole. SPDX-License-Identifier: GPL-3.0-or-later
const dv=u=>new DataView(u.buffer,u.byteOffset,u.byteLength);
const slice=async(f,a,n)=>{const u=new Uint8Array(await f.slice(a,a+n).arrayBuffer());if(u.length!==n)throw Error("el archivo está cortado o incompleto");return u};
const u64=(v,o)=>Number(v.getBigUint64(o));
async function openWua(f){
  const ft=dv(await slice(f,f.size-144,144));
  if(ft.getUint32(140)!==0x169f52d6||ft.getUint32(136)!==0x61bf3a01)throw Error("no es un WUA válido o está incompleto");
  if(u64(ft,128)!==f.size)throw Error("el tamaño del WUA no coincide con el que declara: puede estar incompleto");
  const sec=i=>[u64(ft,i*16),u64(ft,i*16+8)];
  const data=sec(0)[0],rec=dv(await slice(f,...sec(1))),names=await slice(f,...sec(2)),tree=dv(await slice(f,...sec(3)));
  const name=o=>{if(o===0x7fffffff)return"";let n=names[o]&0x7f;if(names[o]&0x80){n|=names[o+1]<<7;o+=2}else o++;return new TextDecoder().decode(names.subarray(o,o+n))};
  const node=i=>{const a=tree.getUint32(i*16),x=tree.getUint32(i*16+4),y=tree.getUint32(i*16+8),h=tree.getUint32(i*16+12);
    return a>>>31?{file:1,name:name(a&0x7fffffff),off:x+(h&0xffff)*2**32,size:y+(h>>>16)*2**32}:{name:name(a&0x7fffffff),start:x,count:y}};
  const kids=n=>Array.from({length:n.count},(_,i)=>node(n.start+i));
  const read=async n=>{const out=new Uint8Array(n.size);
    for(let b=Math.floor(n.off/65536);b*65536<n.off+n.size;b++){
      const r=Math.floor(b/16)*40;let at=u64(rec,r);for(let i=0;i<b%16;i++)at+=rec.getUint16(r+8+i*2)+1;
      const len=rec.getUint16(r+8+(b%16)*2)+1;let p=await slice(f,data+at,len);if(len<65536)p=fzstd.decompress(p);
      const from=Math.max(0,n.off-b*65536),to=Math.min(65536,n.off+n.size-b*65536);
      if(p.length<to)throw Error("bloque dañado en el WUA");out.set(p.subarray(from,to),b*65536+from-n.off)}
    return out};
  return{root:node(0),kids,read}}
