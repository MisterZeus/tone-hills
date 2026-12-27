const test=require('node:test'),assert=require('node:assert'),fs=require('fs'),path=require('path');
const RATE=48000,load=async()=>{const {instance}=await WebAssembly.instantiate(fs.readFileSync(path.join(__dirname,'..','tone-hills.wasm')));const e=instance.exports;e.th_init(RATE);return e};
const play=(e,sec,fn)=>{const l=new Float32Array(e.memory.buffer,e.th_input(0),480),r=new Float32Array(e.memory.buffer,e.th_input(1),480);let n=0;for(let b=0;b<sec*100;b++){for(let i=0;i<480;i++,n++)[l[i],r[i]]=fn(n/RATE);e.th_feed(480)}};
const heights=e=>new Float32Array(e.memory.buffer,e.th_heights(),768),top=y=>{let k=0;y.forEach((v,i)=>{if(v>y[k])k=i});return k};
const sine=(f,t)=>Math.sin(2*Math.PI*f*t);

for(const f of[55,82.41,440,1046.5,4186])test(f+' Hz is drawn at the right pitch',async()=>{
  const e=await load();play(e,2,t=>[.2*sine(f,t),.2*sine(f,t)]);const y=heights(e),k=top(y),q=k+.5*(y[k-1]-y[k+1])/(y[k-1]-2*y[k]+y[k+1]);
  const cents=1200*Math.log2(13.75*2**(q/72)/f);assert.ok(Math.abs(cents)<4,cents+' cents out');
});
test('left and right are told apart',async()=>{
  const e=await load();play(e,1,t=>[.3*sine(300,t),.3*sine(2000,t)]);const s=new Float32Array(e.memory.buffer,e.th_sides(),768),at=f=>s[Math.round(72*Math.log2(f/13.75))];
  assert.ok(at(300)<-.8);assert.ok(at(2000)>.8);
});
test('matching hearing sinks the bass, playing or paused',async()=>{
  const at=(e,f)=>heights(e)[Math.round(72*Math.log2(f/13.75))],mix=t=>{const x=.1*(sine(55,t)+sine(1046.5,t));return[x,x]};
  const run=async m=>{const e=await load();e.th_set_hearing_match(m);play(e,3,mix);return e},none=await run(0),some=await run(.4),full=await run(1);
  const share=e=>at(e,55)/at(e,1046.5);assert.ok(share(none)>.8,share(none));assert.ok(share(some)<.6&&share(some)>.2,share(some));assert.ok(share(full)<.12,share(full));
  none.th_set_hearing_match(1);assert.ok(Math.abs(share(none)-share(full))<.03,share(none)+' after a change, '+share(full)+' from the start');   /* no new sound in between */
  none.th_set_hearing_match(0);assert.ok(share(none)>.8,share(none));
});
test('turning the colours moves the hills but not the white tips or the dark',async()=>{
  const e=await load(),W=300,H=300;play(e,2,t=>[.2*sine(440,t),.2*sine(440,t)]);
  const look=d=>{e.th_set_hue(d);e.th_render(W,H,100,2000,255,1);return new Uint8Array(e.memory.buffer,e.th_pixels(),W*H*4).slice()};
  const start=look(0),line=p=>[...p.subarray(4*(W*141+20),4*(W*141+20)+3)];
  assert.deepEqual(line(start),[28,58,255]);assert.deepEqual(look(360),start);assert.deepEqual(look(-240),look(120));
  const red=line(look(120));assert.ok(red[0]>200&&red[2]<90,red);
  for(let d=0;d<360;d+=20){const p=look(d),[r,g,b]=line(p);const y=.2126*(r/255)**2.2+.7152*(g/255)**2.2+.0722*(b/255)**2.2;assert.ok(y<.36,d+' too bright: '+y);assert.deepEqual([...p.subarray(4*(W*60+150),4*(W*60+150)+4)].length,4)}
});
test('the shortcut for mono sound ends as soon as the ears differ',async()=>{
  const e=await load(),at=()=>new Float32Array(e.memory.buffer,e.th_sides(),768)[Math.round(72*Math.log2(700/13.75))];
  play(e,3,t=>[.2*sine(700,t),.2*sine(700,t)]);assert.ok(Math.abs(at())<.01,at());
  play(e,1,t=>[0,.2*sine(700,t)]);assert.ok(at()>.8,at());play(e,1,t=>[.2*sine(700,t),0]);assert.ok(at()<-.8,at());
});
test('noise is not taken for harmony, but a chord over noise is',async()=>{
  let seed=5;const rnd=()=>(seed=seed*16807%2147483647)/1073741823.5-1;
  const joined=async chord=>{const e=await load();let lo=0,n=0;const f=t=>{lo+=.02*(rnd()-lo);const x=lo*1.5+.02*rnd()+(chord?.06*(sine(220,t)+sine(277.18,t)+sine(329.63,t)):0);return[x,x]};
    play(e,2,f);for(let i=0;i<200;i++){play(e,.03,f);n+=e.th_harmony_count()>0}return n/200};
  const noise=await joined(false),chord=await joined(true);assert.ok(noise<.5,'noise joined '+noise);assert.ok(chord>.95,'chord joined '+chord);
});
test('silence stays flat',async()=>{const e=await load();play(e,3,()=>[0,0]);assert.ok(Math.max(...heights(e))<1e-4)});
test('quiet sound is still visible, and loud sound fits',async()=>{
  for(const v of[.004,1]){const e=await load();play(e,2,t=>[v*sine(440,t),v*sine(440,t)]);const h=Math.max(...heights(e));assert.ok(h>.15&&h<=1,v+' gives '+h)}
});
test('a fifth is joined, a clash is not',async()=>{
  const two=async f=>{const e=await load();play(e,1.5,t=>{const x=.15*(sine(440,t)+sine(f,t));return[x,x]});return e.th_harmony_count()};
  assert.equal(await two(659.26),2);assert.equal(await two(622.25),0);
});
test('drawing at awkward sizes is safe',async()=>{
  const e=await load();play(e,.5,t=>[sine(200,t),0]);for(const[w,h]of[[200,150],[1600,1200],[5000,5000],[333,777]])for(const on of[0,255])for(const s of[1,5])e.th_render(w,h,14,22000,on,s);
});
test('sizes and ranges that make no sense are ignored',async()=>{
  const e=await load();play(e,.5,t=>[sine(200,t),0]);
  for(const a of[[0,300,55,2000],[5,300,55,2000],[300,0,55,2000],[-5,-5,55,2000],[300,300,440,440],[300,300,2000,100],[300,300,0,2000]])e.th_render(...a,255,3);
  e.th_render(300,300,55,2000,255,-3);play(e,.1,t=>[sine(200,t),0]);
});
test('feeding and drawing before th_init are safe',async()=>{
  const {instance}=await WebAssembly.instantiate(fs.readFileSync(path.join(__dirname,'..','tone-hills.wasm')));const e=instance.exports;
  play(e,.1,t=>[sine(200,t),0]);e.th_render(300,300,55,2000,255,3);
});
