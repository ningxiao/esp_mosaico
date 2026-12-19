'use strict';
const $ = q=>document.querySelector(q);
const {colors,sizes,icons}=msUI;
const screenStyle=$('#screen').style;
for(const [key,color] of Object.entries(colors))screenStyle.setProperty('--color-'+key,color);
for(const [key,size] of Object.entries(sizes))screenStyle.setProperty('--size-'+key,size*100/sizes.screen+'cqw');
const dots=[colors.dot0,colors.dot1,colors.dot2,colors.dot3,colors.dot4];
function icon(n){return '<svg aria-hidden="true" viewBox="0 0 24 24"><path d="'+icons[n]+'"/></svg>'}
document.querySelectorAll('i[data-icon]').forEach(i=>i.innerHTML=icon(i.dataset.icon));
const scenes=[
 ['雪夜来访','雪落在红屋顶上，门外响起一串轻轻的脚步声。'],
 ['点亮木屋','先燃起壁炉，再让树梢的星星点亮整间屋子。'],
 ['星火暖屋','炉火正旺，沙发上的小猫睡着了。要出去堆雪人吗？'],
 ['雪夜漫步','给雪人围上围巾，沿着灯火去广场走走。'],
 ['星光焰火','雪花和烟花在小镇上空相遇。烟花落幕，自动回屋。'],
 ['江南灯会','一盏宫灯照石桥。轻触花灯换个图案，等雪橇飞过月亮。']
];
const festival=()=>s.scene===5;
const hasArt=()=>s.scene===2||festival();
const riverMovie=()=>s.lights?'5.mp4':'dim.mp4';
const video=$('video'),music=$('#music'),speech=$('#speech'),reply=$('#reply'),
      sheet=$('#sheet'),body=$('#sheetBody'),screenBox=$('#screen'),dock=$('#dock');
let boot,s,paused=false,panel='',timer,live=false,deep=false,voice=true,tick=0;
let queue=Promise.resolve(),gestures;
// A wish is local to this walk. Never send its progress to the model.
let wish=null,blessingTimer;
function updateWish(){
 clearTimeout(blessingTimer);
 const button=$('#wish'),note=$('#wishNote');
 let label='',message='';
 if(s.scene===2)label='送一盏心愿灯';
 else if(wish){
  if(s.scene===3)message='雪人带着你的'+boot.names[wish.pattern]+'去看烟花';
  if(s.scene===4)label='去江南放灯';
  if(festival())label='点亮心愿灯';
 }
 $('#journey').hidden=!label&&!message;
 $('#wish span').textContent=label;button.hidden=!label;
 note.textContent=message;note.hidden=!message;
 if(wish&&message)$('#sceneInfo').textContent=message+'。';
 if(wish&&label)$('#sceneInfo').textContent=s.scene===4?'烟花映出一座石桥。带上心愿，去江南放灯吧。':'你的'+boot.names[wish.pattern]+'已经挂上宫灯了。点亮它，收下祝福。';
}
function followWish(){
 if(s.scene===2)show('wish');
 else if(wish&&s.scene===4)return apply('jiangnan',0,null,'river');
 else if(wish&&festival())return apply('lights',1,null,'light');
}
function blessWish(){
 const note=$('#wishNote');
 $('#journey').hidden=false;note.hidden=false;
 note.textContent='愿这盏灯，照亮你回家的路。';
 $('#sceneInfo').textContent='你的心愿灯亮了！'+note.textContent;
 blessingTimer=setTimeout(updateLights,4900);
}
async function post(path,data,signal){
 const raw=data instanceof Blob;
 const r=await fetch('/'+path,{method:'POST',headers:{'X-Theatre':'1'},body:raw?data:JSON.stringify(data),signal});
 if(!r.ok){
  const {status,code}=await r.json().catch(()=>({}));
  if(status===429)throw Error('模型限流'+(code?'（'+code+'）':'')+'。稍后再试，或点击右侧模式切回本地演示。');
  if([401,403].includes(status))throw Error('请检查智谱密钥和模型权限。');
  throw Error('请求未完成，请检查模型配置和网络。');
 }
 return path==='tts'||path==='preview'?r.blob():r.json()
}
function apply(action,value=0,arrival,step){
 if(action==='volume'&&value===0){clearCue();silence(false)}
 if(opening&&(action==='music'||action==='play'))clearCue();
 // Don't apply an old video's end or a preview to a different scene if an
 // earlier command reaches the queue first.
 const origin=(action==='next'||arrival)?s.scene:null;
 queue=queue.then(async()=>{
   if(origin!==null&&s.scene!==origin)return;
   // Resolve both local operations before publishing either. A failed request
   // cannot leave the current room dark or override a more recent scene.
   let state=s;
   if(step==='send'){
     if(s.scene!==2)return;
     state=await post('action',{state,action:'pattern',value});
     value=0;
   }else if(step==='river'){
     if(s.scene!==4||!wish)return;
     state=await post('action',{state,action:'lights',value:0});
   }else if(step==='toggle'){
     if(!festival()||wish)return;
     value=s.lights?0:1;
   }else if(step==='light'&&(!wish||!festival()))return;
   const navigating=['scene','swipe','replay','home','outside','fireworks','jiangnan'].includes(action);
   const leaving=wish&&!step&&navigating;
   if(leaving&&festival()&&wish.lights!==s.lights)
     state=await post('action',{state,action:'lights',value:wish.lights});
   const next=await post('action',{state,action,value});
   // Request the new state while sliding. Keep the outgoing scene intact until landing.
   if(arrival)await arrival;
   const last=s; s=next;
   if(leaving||(action==='next'&&last.scene===4))wish=null;
   if(step==='send')wish={pattern:s.pattern};
   if(wish&&action==='pattern')wish.pattern=s.pattern;
   if(step==='river')wish.lights=last.lights;
   const delivered=wish&&festival()&&action==='lights'&&s.lights;
   if(delivered)wish=null;
   if(last.scene!==s.scene||['scene','replay','home','outside','fireworks','jiangnan'].includes(action))playScene(last.scene,action);
   else if(['pattern','lights','brightness','fire'].includes(action)){
     if(last.lights!==s.lights){
       if(festival()){
         const seconds=video.currentTime;
         video.src=riverMovie();
         video.currentTime=seconds;
         playVideo();
       }else prepareNeighbors();
     }
     updateLights();
     if(delivered)blessWish();
   }
   if(last.music!==s.music||last.playing!==s.playing||last.volume!==s.volume)audio();
   wake();
 }).catch(e=>{reply.textContent=e.message});
 return queue;
}
function wake(){
 screenBox.classList.remove('quiet');
 clearTimeout(timer);
 timer=setTimeout(()=>{
   if(!panel&&!paused&&!recording&&!screenBox.querySelector('button:focus-visible'))screenBox.classList.add('quiet')
 },6500);
}
// Keep one video decoder. Move the exact same still from the preview to the
// centre while its movie loads, even when the server forbids HTTP caching.
const stills=new Map();
function firstFrame(layer,n){
 const file='start'+(n===5&&!s.lights?'dim':n)+'.jpg';
 if(!stills.has(file)){
   const image=new Image();
   image.alt='';image.src=file;
   stills.set(file,image);
 }
 const box=layer.querySelector('.still'),image=stills.get(file);
 if(box.firstChild!==image)box.replaceChildren(image);
}
function decorate(layer,n){
 const room=n===2,wall=layer.querySelector('.matrix');
 layer.classList.toggle('river',n===5);
 const brightness=s.brightness/100*(room&&!s.lights ? .48 : 1);
 layer.style.filter=brightness===1?'none':'brightness('+brightness+')';
 layer.querySelector('.flame').style.opacity=room&&!s.fire?1:0;
 wall.hidden=!room&&n!==5;
 if(!wall.hidden)draw(wall,s.pattern,n);
}
function adjacent(direction){return (s.scene+direction+scenes.length)%scenes.length}
function prepareNeighbors(){
 firstFrame($('#previous'),adjacent(-1));
 firstFrame($('#next'),adjacent(1));
}
function playScene(previous,action){
 endCue();
 gestures.reset();
 paused=false;
 const n=s.scene;
 const intro=boot?.opening?.[n];
 const fromStart=previous===undefined||action==='replay';
 opening=!!intro&&(fromStart||(opening&&action==='next'))&&!s.playing&&!cueMuted();
 $('#sceneName').textContent=scenes[n][0];
 $('#sceneInfo').textContent=scenes[n][1];
 $('#chapter').textContent='0'+(n+1)+' / 06';
 screenBox.classList.toggle('festival',festival());
 $('#chapters').querySelectorAll('button').forEach((b,j)=>{
   b.classList.toggle('active',n===j); b.setAttribute('aria-pressed',n===j)
 });
 $('.back').hidden=n<3||festival();
 dock.hidden=!$('.back').hidden;
 $('#outdoor').innerHTML=icon(n<3?'snow':'back');
 $('#outdoor').setAttribute('aria-label',festival()?'返回木屋':n<3?'出门堆雪人':'结束漫步');
 video.loop=n===2||festival();
 const picture=$('#picture');
 firstFrame(picture,n);
 prepareNeighbors();
 picture.classList.add('loading');
 video.onloadeddata=()=>{if(video.readyState>=2)picture.classList.remove('loading')};
 video.src=festival()?riverMovie():n+'.mp4';
 if(opening)unlockCues();
 beginCue(opening?intro:boot?.cues?.[previous]?.[n]);
 playVideo();
 updateLights();
}
function playVideo(){
 $('#pause').innerHTML=icon(paused?'play':'pause')+(paused?'继续':'暂停');
 if(paused){pauseCue();video.pause()}
 else video.play().catch(e=>{if(e.name==='NotAllowedError'){paused=true;playVideo()}});
}
function lightControl(){
 if(!festival())return show('lights');
 if(!wish)return apply('lights',0,null,'toggle');
}
function updateLights(){
 const bulb=$('#bulb');
 bulb.hidden=festival()&&!!wish;
 bulb.title=festival()?(s.lights?'关闭花灯':'点亮花灯'):'灯光控制';
 bulb.setAttribute('aria-label',bulb.title);
 if(festival())bulb.setAttribute('aria-pressed',String(!!s.lights));
 else bulb.removeAttribute('aria-pressed');
 const room=s.scene===2;
 decorate($('#picture'),s.scene);
 if(room)$('#sceneInfo').textContent=s.fire?scenes[2][1]:'壁炉里的木柴静静躺着，小猫还在做梦。';
 if(festival())$('#sceneInfo').textContent=s.lights?scenes[5][1]:'月亮升起来了。点一下灯泡，让河灯和宫灯亮起来。';
 updateWish();
}
function draw(c,n,scene=c.id==='matrix'?s.scene:undefined){
 const ctx=c.getContext('2d'),size=c.width/16;
 const rows=boot.matrix[n][tick%11];
 ctx.clearRect(0,0,c.width,c.height);
 for(let y=0;y<16;y++)for(let x=0;x<16;x++){
   const a=rows[y]&(32768>>x);
   let color=dots[n%dots.length];
   if(n===0)color=y<2?colors.star:y>=14?colors.trunk:(x*3+y+tick)%10===0?colors.berry:colors.tree;
   if(n===1)color=colors.heart;
   if(scene===5)color=s.lights?'#ffed98':'#cf9656';
   ctx.fillStyle=a?color:'#ffffff0f';
   ctx.beginPath();ctx.arc((x+.5)*size,(y+.5)*size,size*.38,0,7);ctx.fill()
 }
}
// Unlock Web Audio in the input event, before waiting for the local action and slide.
let effects, cue, opening=false;
const cueBuffers=new Map();
function unlockCues(){
 if(!globalThis.AudioContext||effects?.state==='running')return;
 try{
  if(!effects){
   effects=new AudioContext();
   effects.onstatechange=syncCue;
  }
  effects.resume().then(syncCue).catch(()=>{});
 }catch{/* The film and controls still work with audio disabled. */}
}
for(const event of ['pointerdown','pointerup','keydown'])document.addEventListener?.(event,unlockCues,true);
document.addEventListener?.('visibilitychange',()=>{
 if(document.hidden){clearCue();if(held)stop(true)}
});
function pauseCue(){
 if(!cue?.source)return;
 cue.source.onended=null;
 cue.source.stop();
 cue.source=null;
}
// The first audio buffer can finish just before its video. Preserve the
// opening across natural ends, but cancel both parts on user interruption.
function endCue(){
 pauseCue();
 cue?.gain?.disconnect();
 cue=null;
}
function clearCue(){opening=false;endCue()}
function cueMuted(){return !s.volume||recording||speaking||narration||document.hidden}
function loadCue(id){
 if(!cueBuffers.has(id)){
   const sound=fetch('/cue-'+id+'.wav').then(r=>{
     if(!r.ok)throw Error('cue');
     return r.arrayBuffer()
   }).then(bytes=>effects.decodeAudioData(bytes)).catch(error=>{
     cueBuffers.delete(id);
     throw error;
   });
   cueBuffers.set(id,sound);
 }
 return cueBuffers.get(id);
}
async function beginCue(id){
 if(!id||!effects||cueMuted())return;
 const job=cue={playing:false};
 try{
   job.buffer=await loadCue(id);
   if(cue!==job)return;
   syncCue();
   // Decode the second phrase before the cut. A failed preload can retry there.
   if(opening&&s.scene===0&&boot.opening[1])loadCue(boot.opening[1]).catch(()=>{});
 }catch{
   if(cue===job)clearCue();
 }
}
function syncCue(){
 if(!cue)return;
 if(cueMuted()||(opening&&s.playing))return clearCue();
 if(effects.state!=='running')return pauseCue();
 if(!cue.playing||!cue.buffer||paused||$('#strip').classList.contains('moving'))return;
 // Skip elapsed samples after a load, stall or drag. Never restart the cue on a rollback.
 const offset=video.currentTime;
 if(offset>=cue.buffer.duration)return endCue();
 if(!cue.gain){
   cue.gain=effects.createGain();
   cue.gain.connect(effects.destination);
 }
 cue.gain.gain.value=s.volume/100;
 if(cue.source)return;
 const source=cue.source=effects.createBufferSource();
 source.buffer=cue.buffer;
 source.connect(cue.gain);
 source.onended=()=>{if(cue?.source===source){cue.source=null;endCue()}};
 source.start(0,offset);
}
video.onplaying=()=>{if(cue){cue.playing=true;syncCue()}};
video.onpause=video.onwaiting=video.onseeking=()=>{if(cue){cue.playing=false;pauseCue()}};
function audio(){
 syncCue();
 if(music.getAttribute('src')!==s.music+'.wav')music.src=s.music+'.wav';
 music.volume=s.volume/100;
 speech.volume=s.volume/100;
 if(s.playing&&!recording&&!speaking)music.play().catch(()=>{
   $('#dock [data-panel="music"]').title='请点一下音乐键开始播放。'
 });
 else music.pause();
}
function closeSheet(){
 sheet.hidden=true;panel='';body.replaceChildren();wake()
}
function show(name){
 if(!boot)return;
 gestures.reset(true);
 wake();panel=name;sheet.hidden=false;
 $('#sheet h2').textContent={music:'圣诞八音盒',patterns:'点阵壁画',wish:'选一个心愿图案',lights:'木屋灯光',settings:'设置',chat:'圣诞信箱'}[name];
 body.innerHTML='';
 body.scrollTop=0;
 function row(label,control){
  const div=document.createElement('label');div.className='row';div.textContent=label;div.append(control);body.append(div);
  return div
 }
 function toggle(title,checked,fn){
  const b=document.createElement('input');b.type='checkbox'; b.checked=checked; b.onchange=()=>fn(b.checked);row(title,b)
 }
 function slider(key,title,min){
  const b=document.createElement('input');b.type='range';b.min=min;b.max=100;b.value=s[key];
  const el=row(title,b);const val=document.createElement('small');el.append(val);val.textContent=b.value+'%';
  b.oninput=()=>{val.textContent=b.value+'%';apply(key,+b.value)}
 }
 if(name==='lights'){
  if(!hasArt())apply('home');
  if(festival())$('#sheet h2').textContent='江南灯火';
  else toggle('壁炉',s.fire,v=>apply('fire',+v));
  toggle(festival()?'宫灯和河灯':'房间灯光',s.lights,v=>apply('lights',+v));
  slider('brightness','屏幕亮度',15)
 }else if(name==='patterns'||name==='wish'){
  if(name==='wish')body.innerHTML='<p>选好就出发，雪人会陪你走到烟花广场。</p>';
  const grid=document.createElement('div');grid.className='grid';body.append(grid);
  boot.names.forEach((x,i)=>{
   const b=document.createElement('button'),c=document.createElement('canvas');
   c.width=c.height=96; b.append(c,x);draw(c,i);b.classList.toggle('active',s.pattern===i);
   b.onclick=()=>{
     if(name==='wish')apply('outside',i,null,'send');
     else {apply('pattern',i);if(!hasArt())apply('home')}
     closeSheet()
   };grid.append(b);
  })
 }else if(name==='music'){
  body.innerHTML='<img src="bauble.png" alt="">';
  boot.songs.forEach((song,i)=>{
    const b=document.createElement('button');b.className='song'+(s.music===i?' active':'');
    b.innerHTML=icon(s.music===i&&s.playing?'pause':'play')+song;
    b.onclick=async()=>{await (s.playing&&i===s.music?apply('play',0):apply('music',i));if(panel===name)show(name)};
    body.append(b)
  });slider('volume','音量',0)
 }else if(name==='settings'){
  body.innerHTML='<p>模拟器使用电脑网络与本地时间。主机通过 Vibe Mode 配网，设备密钥仅限当前会话。</p>';
  const lantern=document.createElement('button');
  lantern.className='scene-link';
  lantern.textContent='前往江南灯会';
  lantern.onclick=()=>{closeSheet();apply('jiangnan')};
  body.append(lantern);
  slider('volume','音量',0);
  toggle('回答语音播报',voice,v=>{voice=v;if(!v)silence()});
  body.insertAdjacentHTML('beforeend','<p>'+(live?'由智谱合成回答，可能产生费用。':'本机普通话演示，音色与智谱不同。')+'点击回复或按 Esc 停止播报。</p>');
  if(boot.live){
   toggle('使用智谱标准 API',live,v=>{
    stop(true);silence();
    live=v;mode();show(name)
   });
   if(live){
    toggle('深度推理',deep,v=>deep=v);
    body.insertAdjacentHTML('beforeend','<p>发送的文字与录音将交给智谱处理，可能产生费用。</p>')
   }
  }else body.insertAdjacentHTML('beforeend','<p>本地演示使用预设指令。要连接智谱，在项目 .env 填写 GLM_API_KEY，设置 AI_LIVE=1 后重启模拟器。</p>');
  body.insertAdjacentHTML('beforeend','<p>轻触麦克风打开圣诞信箱，长按说话，松开发送。侧键短按重播，长按说话。数字键 1–6 切换场景。倒计时以北京时间 12 月 25 日零点为准。</p>');
  if(boot.weather)body.insertAdjacentHTML('beforeend','<p>点击顶部天气，将发送配置的经纬度至 Open-Meteo。</p>');
  else body.insertAdjacentHTML('beforeend','<p>点击顶部「北极圈天气」查询芬兰罗瓦涅米的天气。自选地点可在 .env 填写 WEATHER_LAT 和 WEATHER_LON 后重启。仅查询时发送坐标至 Open-Meteo。</p>')
 }else if(name==='chat'){
  body.innerHTML='<p>'+(live?'长按麦克风说话，松开后交给智谱识别。按 Esc 取消录音。':'本地演示支持文字指令。要使用语音，请在设置中启用智谱 API。')+'</p><button class="primary">输入一条消息</button><button id="settingsLink">查看设置</button>';
  body.querySelector('.primary').onclick=()=>{closeSheet();$('#ask input').focus()};
  $('#settingsLink').onclick=()=>show('settings');
 }
}
function mode(){$('#mode').textContent=live?'智谱在线':'本地演示';$('#mode').classList.toggle('live',live)}
let speaking=false,recording=false,busy=false,rec=null,held=null;
let narration=null,voiceEpoch=0,micEpoch=0;
function silence(resume=true){
 // Invalidate speech even if the answer or the WAV is still in flight.
 ++voiceEpoch;
 const job=narration;
 if(!job)return;
 narration=null;
 clearTimeout(job.timer);
 job.controller?.abort();
 if(job.utterance){
   job.utterance.onend=job.utterance.onerror=null;
   globalThis.speechSynthesis.cancel();
 }
 if(job.url){
   speech.onended=speech.onerror=null;
   speech.pause();speech.removeAttribute('src');
   URL.revokeObjectURL(job.url);
 }
 reply.title='';reply.style.cursor='';$('#stopStory').hidden=true;
 if(speaking){speaking=false;if(resume)audio()}
}
reply.onclick=()=>silence();
$('#stopStory').onclick=()=>silence();
globalThis.addEventListener?.('pagehide',()=>{clearCue();silence(false)});
function localMandarin(){
 if(!globalThis.SpeechSynthesisUtterance)return;
 // Never fall through to an unspecified system voice. It may be remote.
 const voices=globalThis.speechSynthesis?.getVoices().filter(v=>
   v.localService===true&&/^zh[-_](?:hans[-_])?cn$/i.test(v.lang))||[];
 return voices.find(v=>/Grandpa|爷爷|爺爺/i.test(v.name))||voices[0]
}
async function narrate(ans){
 clearCue();
 const job=narration={};
 $('#stopStory').hidden=false;
 reply.title='点击停止播报';reply.style.cursor='pointer';
 const finish=failed=>{
   if(narration!==job)return;
   silence();
   if(failed)reply.textContent+='（未能播报）';
 };
 job.timer=setTimeout(()=>finish(true),90000);
 try{
   const local=!ans.live&&localMandarin();
   if(local){
     const line=job.utterance=new SpeechSynthesisUtterance(ans.text);
     line.lang='zh-CN';line.voice=local;line.volume=s.volume/100;
     line.rate=.93;line.pitch=.93;
     line.onend=()=>finish(false);line.onerror=()=>finish(true);
     speaking=true;audio();
     globalThis.speechSynthesis.speak(line);
     return;
   }
   job.controller=new AbortController();
   const wav=await post(ans.live?'tts':'preview',{text:ans.text},job.controller.signal);
   if(narration!==job)return;
   job.url=URL.createObjectURL(wav);
   speech.onended=()=>finish(false);speech.onerror=()=>finish(true);
   speech.src=job.url;
   speaking=true;audio();await speech.play();
 }catch{finish(true)}
}
async function ask(text){
 if(!text.trim()||busy||recording)return;
 busy=true;$('#send').disabled=true;
 silence();
 const speak=voice&&s.volume>0,epoch=voiceEpoch;
 reply.textContent=live?'正在等北极的回信…':'正在拆信…';
 try{
  const ans=await post('ask',{text,live,deep,scene:s.scene});
  if((['pattern','lights'].includes(ans.action)&&!hasArt())||(ans.action==='fire'&&s.scene!==2))await apply('home');
  await apply(ans.action,ans.value);
  if(festival()&&!ans.live&&ans.action==='pattern')ans.text='宫灯上亮起了'+boot.names[s.pattern]+'。';
  reply.textContent=ans.text;reply.scrollTop=0;
  if(speak&&epoch===voiceEpoch&&voice&&s.volume>0&&(!ans.live||live))void narrate(ans);
 }catch(e){reply.textContent=e.message}
 finally{busy=false;$('#send').disabled=false}
}
function encodeWav(buf){
 const a=new ArrayBuffer(44+buf.length*2),v=new DataView(a);
 function ascii(i,t){for(const ch of t)v.setUint8(i++,ch.charCodeAt(0))}
 ascii(0,'RIFF');v.setUint32(4,a.byteLength-8,true);ascii(8,'WAVEfmt ');
 v.setUint32(16,16,true);v.setUint16(20,1,true);v.setUint16(22,1,true);
 v.setUint32(24,16000,true);v.setUint32(28,32000,true);v.setUint16(32,2,true);
 v.setUint16(34,16,true);ascii(36,'data');v.setUint32(40,buf.length*2,true);
 buf.forEach((p,i)=>v.setInt16(44+i*2,Math.min(1,Math.max(-1,p))*32767,true));
 return new Blob([a],{type:'audio/wav'})
}
function bindSpeechKey(key,tap){
 let wait,long=false;
 key.onpointerdown=e=>{
  if(held||!e.isPrimary||e.button!==0)return;
  key.setPointerCapture(e.pointerId);
  const press=held={key,id:e.pointerId,epoch:micEpoch};
  long=false;
  wait=setTimeout(()=>{
    if(held!==press)return;
    long=true;
    if(press.epoch===micEpoch)listen(press);
  },420);
 };
 key.onpointerup=key.onpointercancel=key.onlostpointercapture=e=>{
  if(held?.key!==key||held.id!==e.pointerId)return;
  held=null;
  clearTimeout(wait);
  if(long)stop(e.type!=='pointerup');
 };
 key.onclick=e=>{if(!long||e.detail===0)tap();long=false};
 key.oncontextmenu=e=>e.preventDefault();
}
async function listen(press){
 if(!live)return show('chat');
 if(busy||recording)return;
 clearCue();
 busy=true;
 const epoch=++micEpoch;
 let stream;
 try{
  stream=await navigator.mediaDevices.getUserMedia({audio:true});
  if(epoch!==micEpoch||!live||press!==held){stream.getTracks().forEach(t=>t.stop());return}
  const ctx=new AudioContext({sampleRate:16000}),chunks=[];
  const mic=ctx.createMediaStreamSource(stream),node=ctx.createScriptProcessor(2048,1,1);
  node.onaudioprocess=e=>chunks.push(e.inputBuffer.getChannelData(0).slice());
  mic.connect(node);node.connect(ctx.destination);recording=true;silence(false);audio();
  rec={stream,ctx,node,chunks,limit:setTimeout(stop,14500)};
  $('#talk').classList.add('record');reply.textContent='正在聆听… 松开发送，Esc 取消。'
 }catch{stream?.getTracks().forEach(t=>t.stop());reply.textContent='麦克风不可用，请使用文字输入。'}
 finally{busy=false}
}
async function stop(cancel=false){
 if(cancel)++micEpoch;
 if(!recording)return;
 clearTimeout(rec.limit);rec.node.disconnect();rec.stream.getTracks().forEach(t=>t.stop());rec.ctx.close();
 recording=false;$('#talk').classList.remove('record');wake();
 if(cancel||!rec.chunks.length){reply.textContent='录音已取消。';rec=null;return audio()}
 busy=true;reply.textContent='正在识别…';
 const epoch=micEpoch;
 try{
  const data=new Float32Array(Math.min(240000,rec.chunks.length*2048));
  for(let i=0;i<rec.chunks.length&&i*2048<data.length;i++)data.set(rec.chunks[i].subarray(0,data.length-i*2048),i*2048);
  rec=null;
  const response=await post('asr',encodeWav(data));busy=false;
  if(epoch!==micEpoch||!live){reply.textContent='录音已取消。';return}
  await ask(response.text)
 }catch(e){reply.textContent=e.message}
 finally{busy=false;audio()}
}
async function weather(){
 $('#weather').disabled=true;
 $('#weather').textContent='查询中';
 try{
  const {temp,code}=await post('weather',{preset:!boot.weather});
  const snow=(code>=71&&code<=77)||code===85||code===86;
  const sky=snow?'雪':code>=95?'雷雨':code>=51?'雨':code>=45?'雾':code>0?'多云':'晴';
  $('#weather').textContent=temp+'°C · '+sky;
  if(snow){apply('pattern',2);if(!hasArt())apply('home')}
  reply.textContent=(boot.weather?'自选地点':'芬兰 · 罗瓦涅米')+'，'+sky+'，'+temp+'°C'+(snow?'。壁炉上方落了一朵雪花。':'。')+' 数据来自 Open-Meteo'
 }catch{$('#weather').textContent='重新查询';reply.textContent='暂时获取不到天气，木屋仍可使用。'}
 finally{$('#weather').disabled=false}
}
function bindSceneGestures(){
 // Capture on a fixed surface. Only the strip moves, never the controls or touch coordinates.
 const stage=$('#stage'),strip=$('#strip'),matrix=$('#matrix');
 const reduced=matchMedia('(prefers-reduced-motion: reduce)');
 const translate=x=>'translate3d('+x+'%,0,0)';
 let drag=null,slide=null,skipClick=false;
 function reset(interrupt=false){
  if(drag&&(interrupt||drag.scene!==s.scene)){
    drag.cancelled=true;
    drag.moving=false;
  }
  slide?.animation.cancel();
  slide=null;
  strip.style.transform='';
  strip.classList.remove('moving');
  syncCue();
 }
 function follow(start,dx){
  if(!start.moving){
    start.moving=true;
    decorate($('#previous'),adjacent(-1));
    decorate($('#next'),adjacent(1));
    strip.classList.add('moving');
    pauseCue();
  }
  start.offset=Math.max(-100,Math.min(100,dx*100/start.width));
  strip.style.transform=translate(start.offset);
 }
 function settle(start,direction){
  const to=-direction*100,distance=Math.abs(to-start.offset);
  if(!start.moving||(!direction&&!distance)||reduced.matches){
    if(start.moving)reset();
    if(direction)apply('swipe',direction);
    else if(start.ended&&start.scene===s.scene)apply('next');
    return;
  }
  const animation=strip.animate([{transform:translate(start.offset)},{transform:translate(to)}],
    {duration:distance?150+distance:0,easing:'cubic-bezier(.22,.7,.28,1)',fill:'forwards'});
  const landing=slide={animation,target:adjacent(direction),ended:start.ended};
  const arrived=animation.finished.catch(()=>{});
  // playScene clears the transform in the same turn that it moves the incoming
  // still to the centre. Also restore the strip on a rollback or failed request.
  const done=direction?apply('swipe',direction,arrived):arrived;
  done.then(()=>{
    if(slide!==landing)return;
    reset();
    if(landing.ended&&start.scene===s.scene)apply('next');
  });
 }
 stage.onpointerdown=e=>{
  if(e.target===matrix)return;
  if(drag){drag.cancelled=true;return}
  if(panel||!e.isPrimary||e.button!==0)return;
  slide?.animation.finish();
  // The first tap on a quiet display reveals the controls, even when away from home.
  skipClick=screenBox.classList?.contains('quiet');
  drag={id:e.pointerId,x:e.clientX,y:e.clientY,width:stage.getBoundingClientRect().width,
        scene:slide?.target??s.scene,offset:0};
  stage.setPointerCapture(e.pointerId);
 };
 stage.onpointermove=e=>{
  if(!drag||drag.id!==e.pointerId||drag.cancelled||panel||slide)return;
  const dx=e.clientX-drag.x,dy=e.clientY-drag.y;
  if(Math.hypot(dx,dy)>8)skipClick=true;
  if(!reduced.matches&&drag.width>0&&(drag.moving||(Math.abs(dx)>8&&Math.abs(dx)>=1.5*Math.abs(dy))))
    follow(drag,dx);
 };
 function finish(e,cancelled){
  if(!drag||drag.id!==e.pointerId)return;
  const start=drag;
  drag=null;
  const dx=e.clientX-start.x,dy=e.clientY-start.y;
  const invalid=cancelled||start.cancelled||panel||start.scene!==(slide?.target??s.scene);
  const swipe=!invalid&&start.width>0&&Math.abs(dx)>=start.width/8&&Math.abs(dx)>=1.5*Math.abs(dy);
  // A browser can still synthesize click after a drag, even when it ended where it started.
  skipClick=skipClick||invalid||swipe||start.ended||Math.hypot(dx,dy)>8;
  if(slide){
    // The preceding local request is still pending. Keep the gesture order.
    skipClick=true;
    if(swipe)apply('swipe',dx<0?1:-1);
    return;
  }
  if(!invalid&&!reduced.matches&&(start.moving||swipe))follow(start,dx);
  settle(start,swipe?(dx<0?1:-1):0);
 }
 stage.onpointerup=e=>finish(e,false);
 stage.onpointercancel=stage.onlostpointercapture=e=>finish(e,true);
 video.onended=()=>{
  endCue();
  if(slide)slide.ended=true;
  else if(drag)drag.ended=true;
  else apply('next');
 };
 stage.onclick=e=>{
  if(e.target===matrix||skipClick||panel)return;
  if((s.scene===3||s.scene===4)&&!wish)apply('home');
  else if(!recording)screenBox.classList.add('quiet');
 };
 return {reset};
}

async function start(){
 boot=await (await fetch('/boot')).json();s=boot.state;
 $('#weather').textContent=boot.weather?'更新天气':'北极圈天气';
 $('#weather').hidden=false;$('#weather').onclick=weather;
 scenes.forEach(([name],i)=>{
  const b=document.createElement('button');b.innerHTML='<img alt="" src="'+i+'.jpg">'+name;
  b.onclick=()=>{closeSheet();apply('scene',i)};$('#chapters').append(b)
 });
 gestures=bindSceneGestures();
 video.onerror=()=>{clearCue();reply.textContent='视频加载失败，请运行 make media 后刷新。'};
 $('#outdoor').onclick=()=>apply(s.scene<3?'outside':'home');$('.back').onclick=()=>apply('home');
 $('#wish').onclick=followWish;
 $('#matrix').onclick=()=>show('patterns');
 $('#close').onclick=closeSheet;
 $('#replay').onclick=()=>{closeSheet();apply('replay')};
 $('#pause').onclick=()=>{paused=!paused;playVideo();wake()};
 $('#bulb').onclick=lightControl;
 bindSpeechKey($('#talk'),()=>show('chat'));
 bindSpeechKey($('#hardware'),()=>apply('replay'));
 document.querySelectorAll('[data-panel]').forEach(b=>b.onclick=()=>show(b.dataset.panel));
 $('#ask').onsubmit=e=>{e.preventDefault();const box=$('#ask input');ask(box.value);box.value=''};
 $('#suggest').querySelectorAll('button').forEach(b=>b.onclick=()=>ask(b.textContent));
 document.onkeydown=e=>{
  if(e.key==='Escape'){closeSheet();stop(true);silence()}
  if(e.target.tagName==='INPUT')return;
  if(/^[1-6]$/.test(e.key))$('#chapters').children[Number(e.key)-1].click();
 };
 screenBox.onpointerdown=screenBox.onfocusin=screenBox.onfocusout=wake;
 screenBox.onpointermove=()=>{if(!screenBox.classList.contains('quiet'))wake()};
 setInterval(()=>{if(!paused)tick++;if(hasArt())draw($('#matrix'),s.pattern)},180);
 playScene();wake()
}
function time(){
 $('#deviceStatus').classList?.toggle('offline',globalThis.navigator?.onLine===false);
 const now=new Date(),clock=now.toTimeString().slice(0,5);
 if($('#clock').textContent!==clock)$('#clock').textContent=clock;
 const label=christmasCountdown(now.getTime())||'';
 const split=label.lastIndexOf(' ');
 const days=split<0?label:label.slice(0,split);
 if($('#days').textContent!==days)$('#days').textContent=days;
 const remaining=$('#remaining');
 if(remaining.hidden!==(split<0))remaining.hidden=split<0;
 remaining.textContent=split<0?'':label.slice(split+1);
}
time();setInterval(time,1000);
const bg=$('#snow'),ctx=bg.getContext('2d');
const particles=Array.from({length:140},()=>[Math.random(),Math.random(),Math.random(),Math.random()]);
function snow(){
 if(bg.width!==innerWidth||bg.height!==innerHeight){bg.width=innerWidth;bg.height=innerHeight}
 ctx.clearRect(0,0,bg.width,bg.height);
 for(const p of particles){
  const [u,v,r,q]=p,x=u*bg.width,y=v*bg.height;
  ctx.fillStyle='rgba(251,220,159,'+(.1+q*.36)+')';ctx.beginPath();
  if(q>.93){const k=1.5+3*r;ctx.moveTo(x,y-k*1.5);ctx.lineTo(x+k/4,y-k/4);ctx.lineTo(x+k,y);ctx.lineTo(x+k/4,y+k/4);ctx.lineTo(x,y+k*1.5);ctx.lineTo(x-k/4,y+k/4);ctx.lineTo(x-k,y);ctx.lineTo(x-k/4,y-k/4)}
  else ctx.arc(x,y,.35+1.1*r,0,7);
  ctx.fill();p[1]=(p[1]+.00011+r*.00022)%1
 }
}
snow();if(!matchMedia('(prefers-reduced-motion: reduce)').matches)setInterval(snow,60);
start().catch(()=>reply.textContent='请检查本地模拟器连接。');
