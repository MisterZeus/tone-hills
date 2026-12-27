/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* Copies the sound passing through to the page, 512 samples at a time. */
registerProcessor('tap',class extends AudioWorkletProcessor{
  constructor(){super();this.n=0;this.spare=[];this.next();this.port.onmessage=e=>{if(this.spare.length<64)this.spare.push(e.data)}}   /* the page hands used memory back */
  next(){[this.a,this.b]=this.spare.pop()||[new Float32Array(512),new Float32Array(512)]}
  process([i]){
    if(i.length){const l=i[0],r=i[1]||l;this.a.set(l,this.n);this.b.set(r,this.n);this.n+=l.length;
      if(this.n>=512){this.port.postMessage([this.a,this.b],[this.a.buffer,this.b.buffer]);this.n=0;this.next()}}
    return true;
  }
});
