/* This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
   If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
{
const $=i=>document.getElementById(i), pic=$('pic'), g=pic.getContext('2d',{alpha:false});
let on=255,E,mem,rate=48000,ctx,tap,src,stream,media,mediaNode,from='tune',playing=false,dirty=true,scale=1,times=[],raised=0,url='',gain=1,W=0,H=0,img,delay=0,queue=[];
/* Everything the visitor has set: the switches, sliders, view, source, and their place in the orchestra's clip. Their song's place is kept with the song. */
const save=()=>{try{localStorage.setItem('tone-hills',JSON.stringify({on,from,spot:at.tune,range:$('range').value,sens:$('sens').value,hear:$('hear').value,hue:$('hue').value,secs:$('secs').value}))}catch{}};
let saved={};
try{const s=JSON.parse(localStorage.getItem('tone-hills')||'null');if(s&&typeof s==='object'){saved=s;if(Number.isInteger(s.on))on=s.on&255;for(const k of['range','sens','hear','hue','secs'])if(s[k]!=null)$(k).value=s[k];if(!$('range').value)$('range').selectedIndex=0}}catch{}
for(const e of document.querySelectorAll('#list input'))e.checked=!!(on&e.id.slice(1));
$('list').onchange=e=>{const b=+e.target.id.slice(1);on=e.target.checked?on|b:on&~b;axis();dirty=true;save()};
const say=t=>$('now').textContent=t;

/* drawing */
function view(){return $('range').value.split(',').map(Number)}
function axis(){
  const [lo,hi]=view(),edge=on&16?1/60:0,w=pic.clientWidth,out=[];let last=-99;
  for(let o=0;o<=9;o++){const f=440*2**(o-4-9/12),x=(edge+(1-2*edge)*Math.log(f/lo)/Math.log(hi/lo))*w;
    if(x>16&&x<w-16&&x-last>34){const s=document.createElement('span');s.textContent='C'+o;s.style.left=x+'px';out.push(s);last=x}}
  $('axis').replaceChildren(...out);
}
function size(){
  const r=pic.getBoundingClientRect(),k=Math.min(devicePixelRatio||1,1080/Math.max(r.width,1))*(playing?scale:1),m=Math.max(k,.5);
  W=Math.max(200,Math.min(1600,Math.round(r.width*m)));H=Math.max(150,Math.min(1200,Math.round(r.height*m)));
  if(pic.width!==W||pic.height!==H){pic.width=W;pic.height=H;img=null;if(E)draw()} axis();dirty=true;   /* redrawn at once, as a new size starts out blank */
}
function draw(){
  const [lo,hi]=view();E.th_render(W,H,lo,Math.min(hi,rate*.47),on,+$('secs').value);
  if(!img||img.data.buffer!==mem.buffer)img=new ImageData(new Uint8ClampedArray(mem.buffer,E.th_pixels(),W*H*4),W,H);  /* the engine's own pixels, not a copy */
  g.putImageData(img,0,0);
}
let last=0,drawn=0;
function loop(now){
  requestAnimationFrame(loop);
  if(now-drawn<10)return;                    /* 60 to 90 pictures a second is plenty: a 120 Hz screen gets every other one */
  const gap=now-drawn,sec=Math.min((now-last)/1000,.25);drawn=last=now;
  if(playing&&from!=='mic'&&media&&media.duration&&!$('seek').matches(':active')){const v=Math.round(1000*media.currentTime/media.duration);if(+$('seek').value!==v)$('seek').value=v}
  const t=performance.now();if(live())advance(sec);
  if(!dirty)return;
  /* Judge speed by the typical frame, so that a slow start doesn't count. Go softer if it struggles, and sharper once if there's plenty of room.
     The size changes before drawing, never after, as changing it wipes the picture. */
  if(times.length===60){const m=times.sort((a,b)=>a-b)[30];times=[];
    if(m>10&&scale>.6){scale*=.85;size()}else if(m<4&&scale<1&&raised<1){raised++;scale=1;size()}}
  dirty=false;draw();const work=performance.now()-t;if(playing)times.push(work);if(timing)measure(now,gap,work);
}

/* Sound arrives in uneven bursts, above all from a microphone. So it waits in a short queue, and each picture takes
   just the time that has passed since the one before. The queue is kept as short as the unevenness allows. */
let waiting=0,start0=0,cushion=.012,late=0;
function advance(sec){
  const aim=((from==='mic'?0:delay/1000)+cushion)*rate,want=sec*rate;
  let n=want+(waiting-want-aim)*.1;if(waiting-aim>.3*rate)n=Math.min(waiting-aim,.25*rate);   /* catch up after a long hold-up */
  n=Math.max(0,Math.min(waiting,Math.round(n)));
  if(waiting<want*.5){late++;cushion=Math.min(.06,cushion+.004)}else cushion=Math.max(.012,cushion-sec*.0003);
  while(n>0){const [l,r]=queue[0],m=Math.min(n,l.length-start0);feed(l,r,start0,m);n-=m;waiting-=m;start0+=m;if(start0===l.length){queue.shift();start0=0;reuse(l,r)}}
}
const flush=()=>{queue.length=waiting=start0=0};
const reuse=(l,r)=>{if(tap&&tap.port)tap.port.postMessage([l,r],[l.buffer,r.buffer])};   /* hand the memory back, to save the browser clearing it up */

/* Add #timing to the address to see how smoothly it runs. */
let timing=false,log=[],heard=0,quiet=0;
const watch=()=>{timing=location.hash==='#timing';$('timing').hidden=!timing;log=[]};
function measure(now,gap,work){
  log.push([now,gap,work,quiet]);quiet=0;while(log[0][0]<now-10000)log.shift();
  if(now-(measure.at||0)<500)return;measure.at=now;const top=i=>Math.max(...log.map(x=>x[i])).toFixed(0),mid=[...log].map(x=>x[2]).sort((a,b)=>a-b)[log.length>>1];
  $('timing').textContent=`${(1000*(log.length-1)/Math.max(1,now-log[0][0])).toFixed(0)} pictures a second, ${W}×${H}. Work ${mid.toFixed(1)} ms, worst ${top(2)}. In the last 10 seconds: longest wait between pictures ${top(1)} ms, for sound ${top(3)} ms. Sound late ${late} times.`;
}

/* sound in */
let ears=null;
function feed(l,r,at=0,count=l.length){
  if(!ears||ears[0].buffer!==mem.buffer)ears=[0,1].map(c=>new Float32Array(mem.buffer,E.th_input(c),8192));
  const [a,b]=ears;
  while(count>0){const n=Math.min(4096,count);for(let j=0;j<n;j++){a[j]=l[at+j]*gain;b[j]=r[at+j]*gain}E.th_feed(n);at+=n;count-=n}
  dirty=true;
}
const live=()=>playing&&(from==='mic'?!!stream:!media.paused);
/* Bluetooth and some phones play sound a little late, so the picture waits for it. */
function take(l,r){
  if(document.hidden||!live())return reuse(l,r);
  if(timing){const t=performance.now();if(heard)quiet=Math.max(quiet,t-heard);heard=t}
  if(from!=='mic')delay=Math.min(ctx.outputLatency||ctx.baseLatency||0,.5)*1000;
  if(waiting>3*rate)flush();
  queue.push([l,r]);waiting+=l.length;
}
async function audio(){
  if(ctx){await ctx.resume();return}
  const AC=window.AudioContext||window.webkitAudioContext;ctx=new AC();
  if(ctx.sampleRate>50000){ctx.close();ctx=new AC({sampleRate:48000})}   /* the history is sized for ordinary rates */
  ctx.resume();
  try{
    await ctx.audioWorklet.addModule('js/tap.js');
    tap=new AudioWorkletNode(ctx,'tap',{numberOfOutputs:1,channelCountMode:'max'});tap.port.onmessage=e=>take(...e.data);
  }catch{                                    /* older or stricter browsers */
    tap=ctx.createScriptProcessor(1024,2,2);tap.onaudioprocess=e=>take(e.inputBuffer.getChannelData(0).slice(),e.inputBuffer.getChannelData(1).slice());
  }
  tap.connect(ctx.destination);              /* the tap itself is silent, but must be connected to run */
  rate=ctx.sampleRate;
}
/* Play/Pause and the choice of source are separate: changing source keeps playing if it was playing, and stays paused if not. */
let file=null,turn=0,fresh=true;
/* The orchestra, as Opus where the browser can play it, and as AAC for older iPhones and Safari. */
const OPUS=!!new Audio().canPlayType('audio/ogg; codecs=opus'),TUNES=(OPUS?['opus','aac']:['aac']).map(k=>new URL($('tune').dataset[k],location).href);
let tuneUrl=TUNES[0];
const at={tune:+saved.spot||0,own:0},len={tune:+$('tune').dataset.length,own:0},BTN={tune:$('tune'),mic:$('mic'),own:$('own')};
if(at.tune>=len.tune)at.tune=0;
/* Browsers never reveal where a file is stored, so the song itself is kept, in this browser's own storage.
   Its name and place are in localStorage too, so that the page can open showing them without waiting. */
const LIMIT=100e6,SONG='tone-hills-song';
let kept=false,picks=0,line=Promise.resolve();
const store=job=>line=line.catch(()=>{}).then(()=>new Promise((ok,no)=>{   /* one job at a time, in order */
  const r=indexedDB.open('tone-hills',1);r.onupgradeneeded=()=>r.result.createObjectStore('song');r.onerror=()=>no(r.error);
  r.onsuccess=()=>{const d=r.result,t=d.transaction('song','readwrite'),q=job(t.objectStore('song'));
    t.oncomplete=()=>{d.close();ok(q.result)};t.onabort=()=>{d.close();no(t.error)}}}));
function place(){                            /* remember how far through the song we are */
  if(loaded()&&playing)at[from]=media.currentTime;
  save();
  if(kept)try{localStorage.setItem(SONG,JSON.stringify({name:file,at:at.own,length:len.own}))}catch{}
}
/* Is the chosen sound the one in the player? Not until it is first played, or after changing source while paused. */
const loaded=()=>from!=='mic'&&!!media&&!!media.duration&&media.src===(from==='tune'?tuneUrl:url);
async function keep(f){
  const mine=++picks;kept=false;len.own=0;try{localStorage.removeItem(SONG)}catch{}
  try{
    if(f.size>LIMIT){await store(s=>s.delete('song'));return}
    await store(s=>s.put(f,'song'));if(mine!==picks)return;
    kept=true;place();show();
  }catch{}                                   /* private window or no room: the song still plays, but isn't kept */
}
function forget(){picks++;kept=false;try{localStorage.removeItem(SONG)}catch{}return store(s=>s.delete('song')).catch(()=>{})}
const lost=()=>{forget();file=null;at.own=0;if(from==='own'){from='tune';fresh=true;stopped("Your music from last time couldn't be opened, so here's the orchestra.")}};
try{const s=JSON.parse(localStorage.getItem(SONG)||'null');if(s&&s.name){file=String(s.name);at.own=+s.at||0;len.own=+s.length||0;kept=true;from='own'}}catch{}
if(saved.from==='mic'||saved.from==='tune')from=saved.from;
const restored=kept?store(s=>s.get('song')).catch(()=>null).then(f=>{if(picks)return;if(f)url=URL.createObjectURL(f);else lost()}):Promise.resolve();
addEventListener('pagehide',place);addEventListener('visibilitychange',()=>{if(document.hidden)place()});
$('forget').onclick=()=>{forget();show();say(file+' is forgotten. You can still play it until you close or reload this page.');$('own').focus()};
function show(){
  $('kept').hidden=!(kept&&from==='own');
  size();awake();                            /* a paused picture is always drawn at full sharpness */
  $('pp').textContent=from==='mic'?(playing?'Mic Off':'Mic On'):playing?'Pause':'Play';   /* what a tap will do */
  for(const k in BTN)BTN[k].setAttribute('aria-pressed',k===from);
  $('seek').toggleAttribute('data-off',from==='mic');if(loaded()&&isFinite(media.duration))len[from]=media.duration;
  $('seek').disabled=!len[from];if(!playing)$('seek').value=len[from]?1000*at[from]/len[from]:0;
}
function describe(){
  const part=from!=='mic'&&at[from]>.1;       /* paused partway, not about to start */
  say(from==='tune'?(playing?'Playing from Beethoven’s Egmont overture, on a loop.':part?'Beethoven’s Egmont overture is paused.':'Beethoven’s Egmont overture is ready. Press Play to hear it.')
    :from==='mic'?(playing?'Listening. Sing, whistle or play something.':'Press Mic On to start listening.')
    :file+(playing?'.':part?' is paused.':' is ready to play.')+' Tap Your music again to choose another file.');
}
/* Keep the screen on while playing, as nobody touches it when they're watching or singing. */
let lock=null;
async function awake(){
  if(!playing){if(lock)lock.release().catch(()=>{});lock=null;return}
  if(lock&&!lock.released||!navigator.wakeLock||document.hidden)return;
  try{const l=await navigator.wakeLock.request('screen');if(playing)lock=l;else l.release()}catch{}
}
addEventListener('visibilitychange',awake);
function halt(){                             /* stop whatever is sounding, and let go of the microphone */
  if(loaded())at[from]=media.currentTime;
  if(media)media.pause();
  place();
  if(stream){src.disconnect();stream.getTracks().forEach(t=>t.stop());stream=null}
}
function stopped(why){playing=false;place();show();if(why)say(why);else describe()}
async function start(){
  const mine=++turn;await audio();
  if(from==='mic'){
    try{
      if(!navigator.mediaDevices)throw 0;
      say('Waiting for the microphone…');
      const s=await navigator.mediaDevices.getUserMedia({audio:{echoCancellation:false,noiseSuppression:false,autoGainControl:false}});
      if(mine!==turn)return s.getTracks().forEach(t=>t.stop());      /* they changed their mind while the browser was asking */
      stream=s;src=ctx.createMediaStreamSource(s);src.connect(tap);s.getTracks()[0].onended=()=>{if(stream===s){halt();stopped('The microphone was disconnected.')}};
    }catch(e){if(mine===turn)stopped(e&&e.name==='NotFoundError'?'No microphone was found.':"The microphone isn't available here. If you're in the Claude app, open this page in a browser, or check the microphone permission.");return}
  }else{
    if(from==='own'&&!url){say('Opening your music…');await restored;if(mine!==turn||!url)return}
    if(!media){media=new Audio();mediaNode=ctx.createMediaElementSource(media);mediaNode.connect(tap);mediaNode.connect(ctx.destination);
      media.onloadedmetadata=show;
      media.onended=()=>{at.own=0;fresh=true;stopped()};
      media.onpause=()=>{if(playing&&from!=='mic'&&media.paused&&!media.ended){at[from]=media.currentTime;stopped()}};      /* paused from outside, such as by unplugged headphones */
      media.onerror=()=>{if(from==='tune'&&playing){turn++;stopped("The orchestra stopped arriving. Check your connection, then press Play to carry on.")}if(from==='own'){forget();file=null;at.own=0;turn++;stopped("This browser can't play that file. Try MP3, WAV, Ogg, Opus or FLAC.")}}}
    for(;;){
      const u=from==='tune'?tuneUrl:url;
      if(media.src!==u||media.error){if(from==='tune')say('Fetching the orchestra…');media.src=u;media.loop=from==='tune';media.currentTime=at[from]}
      try{await media.play();break}catch(e){
        if(mine!==turn)return;
        if(!media.error)return stopped(e.name==='NotAllowedError'?'Press Play to start.':'');
        if(from!=='tune')return;             /* onerror has explained it */
        tuneUrl=TUNES[TUNES.indexOf(tuneUrl)+1]||'';          /* try the other copy */
        if(!tuneUrl){tuneUrl=TUNES[0];return stopped("The orchestra couldn't be loaded. Check your connection, then press Play to try again.")}
      }
    }
    if(mine!==turn)return;
  }
  if(fresh){flush();E.th_init(rate);fresh=false}
  playing=true;show();describe();
}
function choose(k){
  const was=playing;turn++;halt();flush();fresh=fresh||k!==from||k==='own';from=k;playing=false;
  save();show();if(was)start();else describe();
}
function pick(f){if(!f||!E)return;if(from==='own'){halt();if(media)media.removeAttribute('src')}if(url)URL.revokeObjectURL(url);url=URL.createObjectURL(f);file=f.name;choose('own');at.own=0;keep(f);show();describe()}
$('pp').onclick=()=>{if(!E)return;if(playing){turn++;halt();stopped()}else start()};
BTN.tune.onclick=()=>{if(E&&from!=='tune')choose('tune')};
BTN.mic.onclick=()=>{if(E&&from!=='mic')choose('mic')};
BTN.own.onclick=()=>{if(!E)return;if(file&&from!=='own')choose('own');else $('file').click()};
$('file').onchange=e=>{const f=e.target.files[0];pick(f);e.target.value=''};
addEventListener('dragover',e=>e.preventDefault());addEventListener('drop',e=>{e.preventDefault();pick(e.dataTransfer.files[0])});
const clock=t=>Math.floor(t/60)+':'+String(Math.floor(t%60)).padStart(2,'0');
$('seek').onfocus=()=>{if(len[from])$('seek').setAttribute('aria-valuetext',clock(playing&&loaded()?media.currentTime:at[from])+' of '+clock(len[from]))};
$('seek').oninput=()=>{if(!len[from])return;at[from]=len[from]*$('seek').value/1000;if(loaded())media.currentTime=at[from];$('seek').onfocus()};
$('seek').onchange=place;

/* Space plays or pauses, but only where it has no other job. A focused button, switch or menu keeps it, and once the Play
   button is out of sight it scrolls the page as usual. Sliders make no use of Space, so it works on those. */
let held=false;                              /* Space went down as Play/Pause, and hasn't come up yet */
const spare=()=>{
  if(document.fullscreenElement)return true;
  const a=document.activeElement;if(a&&a!==document.body&&a.type!=='range')return false;
  const r=$('pp').getBoundingClientRect();return document.elementFromPoint(r.x+r.width/2,r.y+r.height/2)===$('pp');
};
addEventListener('keydown',e=>{
  if(e.key!==' '||e.defaultPrevented||e.shiftKey||e.ctrlKey||e.altKey||e.metaKey||$('pp').disabled)return;
  if(!held&&(e.repeat||!spare()))return;
  e.preventDefault();if(!e.repeat){held=true;$('pp').click()}
});
addEventListener('keyup',e=>{if(e.key===' '&&held){held=false;e.preventDefault()}});      /* so that a button focused in full screen isn't pressed too */
addEventListener('blur',()=>held=false);

/* settings */
const sens=()=>{gain=10**($('sens').value/20);$('sens').setAttribute('aria-valuetext',(+$('sens').value>0?'+':'')+$('sens').value+' decibels')};sens();
/* The dashed line in the loudness diagram moves with the slider: it is that share of the way from flat to the Talking curve. */
const hear=()=>{const v=+$('hear').value,p=$('talk').getAttribute('points').split(' ').map(q=>q.split(',').map(Number)),flat=+$('talk').dataset.flat;
  $('hearv').textContent=v;$('hear').setAttribute('aria-valuetext',v+' percent');if(E)E.th_set_hearing_match(v/100);
  $('ours').setAttribute('points',p.map(([x,y])=>x+','+(flat+(y-flat)*v/100).toFixed(1)).join(' '));dirty=true};
hear();$('hear').oninput=()=>{hear();save()};
/* The three colours turn together, and the descriptions name what they have become. */
const NAMES=[[14,'red'],[42,'orange'],[66,'yellow'],[100,'lime'],[144,'green'],[174,'turquoise'],[202,'cyan'],[218,'sky blue'],[252,'blue'],[278,'purple'],[318,'magenta'],[345,'pink'],[361,'red']];
const called=h=>NAMES.find(n=>(h%360+360)%360<n[0])[1];
const hue=()=>{const v=+$('hue').value,c={mid:called(232+v),left:called(296+v),right:called(188+v)};
  for(const k in c)for(const e of document.querySelectorAll('.c-'+k))e.textContent=c[k];
  $('hue').setAttribute('aria-valuetext',`${c.mid}, with ${c.right} for right and ${c.left} for left`);if(E)E.th_set_hue(v);dirty=true};
hue();$('hue').oninput=()=>{hue();save()};
const secs=()=>{$('secsv').textContent=$('secs').value;$('secs').setAttribute('aria-valuetext',$('secs').value+' seconds')};secs();
$('sens').oninput=()=>{sens();save()};$('secs').oninput=()=>{secs();dirty=true;save()};$('range').onchange=()=>{axis();dirty=true;save()};
const point=e=>{const r=pic.getBoundingClientRect(),[lo,hi]=view(),ed=on&16?1/60:0,t=((e.clientX-r.left)/r.width-ed)/(1-2*ed);if(t<0||t>1)return $('read').textContent='';
  const f=lo*(hi/lo)**t,m=Math.round(69+12*Math.log2(f/440));$('read').textContent=['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'][(m+120)%12]+(Math.floor(m/12)-1)+'  '+Math.round(f)+' Hz'};
addEventListener('hashchange',watch);watch();
pic.onpointermove=pic.onpointerdown=point;pic.onpointerleave=()=>$('read').textContent='';
if(document.fullscreenEnabled){$('full').onclick=()=>$('stage').requestFullscreen().catch(()=>$('full').hidden=true)}else $('full').hidden=true;

/* start */
/* The opening still comes from its own short clip, so that the page opens quickly and the music is only fetched if someone plays it. */
const unpack=data=>new Promise((ok,no)=>{const c=new (window.OfflineAudioContext||window.webkitOfflineAudioContext)(2,1,48000),p=c.decodeAudioData(data,ok,no);if(p&&p.catch)p.catch(no)});
async function still(){
  const {stillOpus,stillAac}=$('tune').dataset;
  for(const u of OPUS?[stillOpus,stillAac]:[stillAac])try{const f=await fetch(u);if(f.ok)return await unpack(await f.arrayBuffer())}catch{}
}
(async()=>{
  try{const f=await fetch(document.querySelector('link[as=fetch]').href);if(!f.ok)throw 0;const r=await WebAssembly.instantiate(await f.arrayBuffer());E=r.instance.exports;mem=E.memory}
  catch{
    /* The engine needs WebAssembly's SIMD instructions, which reached iPhones with iOS 16.4. This tiny module uses one. */
    const old=typeof WebAssembly!=='undefined'&&!WebAssembly.validate(new Uint8Array([0,97,115,109,1,0,0,0,1,5,1,96,0,1,123,3,2,1,0,10,10,1,8,0,65,0,253,15,253,98,11]));
    if(old){$('old').textContent="This browser is too old for Tone Hills. On an iPhone or iPad, please update to iOS 16.4 or later. On anything else, please update your browser. If you can't update, try a newer device.";$('old').hidden=false;$('stage').hidden=$('full').hidden=true}
    say(old?"Tone Hills can't run in this browser.":typeof WebAssembly==='undefined'?"Tone Hills needs WebAssembly, which this browser is blocking. If you use NoScript or a strict security setting, allow it for this page and reload.":"The sound engine didn't load. Check your connection and any script blocker, such as NoScript, then reload.");for(const b of['pp','tune','mic','own'])$(b).disabled=true;return}
  show();if(from!=='tune'||at.tune>.1)describe();
  hear();hue();const o=new ResizeObserver(size);o.observe(pic);size();requestAnimationFrame(loop);
  /* a still from the orchestra, worked out in short slices so that nothing freezes */
  const t=await still();if(!t||ctx)return;
  const L=t.getChannelData(0),R=t.numberOfChannels>1?t.getChannelData(1):L;E.th_init(t.sampleRate);rate=t.sampleRate;
  for(let a=0;a<L.length&&!ctx;a+=4096){feed(L.subarray(a,a+4096),R.subarray(a,a+4096));if((a/4096&1)===0)await new Promise(r=>setTimeout(r))}
})();
}
