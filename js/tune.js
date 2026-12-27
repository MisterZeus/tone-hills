/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* The built-in tune: a small round in D, made from sums of sine waves.
   Runs as a worker, so the page stays responsive; page.js calls it directly if workers are refused. */
const SINE=new Float32Array(8193);for(let i=0;i<=8192;i++)SINE[i]=Math.sin(2*Math.PI*i/8192);
function TUNE(){
  const sr=44100,beat=.42,bars=12,len=Math.round(bars*4*beat*sr),L=new Float32Array(len),R=new Float32Array(len),TAU=2*Math.PI;
  const note=(t,m,d,v,pan,kind)=>{const f=440*2**((m-69)/12),n0=Math.round(t*sr),n=Math.round((d+.5)*sr),gl=Math.cos((pan+1)*Math.PI/4),gr=Math.sin((pan+1)*Math.PI/4);
    const hs=kind==='pluck'?[1,.5,.32,.2,.12,.07]:kind==='voice'?[1,.62,.5,.2,.09]:[1,.35,.12];
    for(let i=0;i<n;i++){const s=i/sr,vib=kind==='voice'?.006*f/5.2*Math.sin(TAU*5.2*s)*Math.min(1,s*3):0,env=(kind==='pluck'?Math.min(1,s*300)*Math.exp(-s*3.2):Math.min(1,s*14))*Math.min(1,Math.max(0,(d+.5-s)/.5));
      let x=0;const p=kind==='pluck'?Math.exp(-s*2):1;for(let h=0;h<hs.length;h++){const q=(h+1)*(f*s-vib)+9;x+=hs[h]*SINE[(q-Math.floor(q))*8192|0]*(h&&kind==='pluck'?p**h:1)}x*=v*env;const k=(n0+i)%len;L[k]+=x*gl;R[k]+=x*gr}};
  let seed=7;const rnd=()=>(seed=seed*16807%2147483647)/1073741823.5-1;
  const hat=(t,v)=>{let p=0;for(let i=0;i<sr*.06;i++){const w=rnd(),x=(w-p)*v*Math.exp(-i/sr*70);p=w;const k=(Math.round(t*sr)+i)%len;L[k]+=x;R[k]+=x}};
  const drum=(t)=>{for(let i=0;i<sr*.25;i++){const s=i/sr,x=.4*Math.exp(-s*16)*Math.sin(TAU*(52*s+3.2*(1-Math.exp(-s*30))));const k=(Math.round(t*sr)+i)%len;L[k]+=x;R[k]+=x}};
  const ch=[[38,62,66,69],[43,62,67,71],[45,61,64,69],[38,57,62,66]],tune=[[74,1],[73,.5],[74,.5],[78,2],[79,1],[78,.5],[76,.5],[74,2],[73,1],[76,1],[81,1],[79,1],[78,3],[0,1]];
  for(let b=0;b<bars;b++){const c=ch[b%4],t=b*4*beat;note(t,c[0],2*beat,.24,0,'soft');note(t+2*beat,c[0]+(b%2?12:7),1.6*beat,.17,0,'soft');
    for(let i=0;i<8;i++)note(t+i*beat/2,c[1+[0,1,2,1,0,2,1,2][i]]+(i>5?12:0),beat*.6,.085,i%2?.85:-.85,'pluck');
    for(let i=0;i<4;i++){if(b>3)hat(t+(i+.5)*beat,.05);if(b>3&&i%2===0)drum(t+i*beat)}}
  for(const [start,up,v] of[[0,0,.11],[4,0,.11],[8,0,.1],[8,-12,.07]]){let t=start*4*beat;for(const [m,d] of tune){if(m)note(t,m+up,d*beat*.92,v,up?-.4:.1,'voice');t+=d*beat}}
  return{sr,L,R};
}
function wav({sr,L,R}){const n=L.length,b=new ArrayBuffer(44+n*4),d=new DataView(b),s=(o,t)=>{for(let i=0;i<t.length;i++)d.setUint8(o+i,t.charCodeAt(i))};
  s(0,'RIFF');d.setUint32(4,36+n*4,true);s(8,'WAVEfmt ');d.setUint32(16,16,true);d.setUint16(20,1,true);d.setUint16(22,2,true);d.setUint32(24,sr,true);d.setUint32(28,sr*4,true);d.setUint16(32,4,true);d.setUint16(34,16,true);s(36,'data');d.setUint32(40,n*4,true);
  const q=new Int16Array(b,44);for(let i=0;i<n;i++){q[2*i]=32767*Math.tanh(L[i]);q[2*i+1]=32767*Math.tanh(R[i])}return b}

if(typeof document==='undefined'&&typeof postMessage==='function'){const t=TUNE(),w=wav(t);postMessage({t,w},[t.L.buffer,t.R.buffer,w])}
