// Run the browser's reply and settings handlers without speakers, a server or API access.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const elements = new Map(), switches = new Map(), requests = [], lines = [], urls = new Set();
const sources=[], cueRequests=[];
let clockLabel='等待校时';
const questions=[];
let decoding;
class MockEffects {
  state='running';
  async resume(){}
  createMediaStreamSource(){return {connect(){}}}
  createScriptProcessor(){return {connect(){},disconnect(){}}}
  close(){}
  async decodeAudioData(id){if(decoding)await decoding.promise;return {id,duration:[0,8.7,1.1,5.27,5][id]}}
  createGain(){return {gain:{},connect(){},disconnect(){}}}
  createBufferSource(){
    return {
      connect(gain){this.gain=gain.gain},
      start(when,offset){this.offset=offset;sources.push(this)},
      stop(){this.stopped=true}
    };
  }
}
const grandpa = {name:'Grandpa', lang:'zh-CN', localService:true};
const remote = {...grandpa, localService:false};
const local = {...grandpa, name:'普通话'};
let voices = [remote, local, grandpa], pending, waiting, fail = false, blocked = false, plays = 0;
const replyText = '欢迎回到木屋。';
function element(){
  const classes=new Set();
  return {
    style:{setProperty(k,v){this[k]=v}},
    classList:{toggle(){},add:c=>classes.add(c),remove:c=>classes.delete(c),contains:c=>classes.has(c)},
    insertAdjacentHTML(){},setPointerCapture(){},querySelector:select,querySelectorAll:()=>[],replaceChildren(){},
    setAttribute(k,v){this[k]=v},getBoundingClientRect(){return {width:480}},
    getContext:()=>new Proxy({},{get:()=>()=>{}}),
    append(child){if(child.type==='checkbox')switches.set(this.textContent,child)},
    getAttribute(key){return this[key]}, removeAttribute(key){delete this[key]},
    pause(){this.paused=true}, async play(){this.paused=false}
  };
}
function select(q){
  if(!elements.has(q))elements.set(q,element());
  return elements.get(q);
}
const music=select('#music'), speech=select('#speech'), reply=select('#reply');
speech.play=async()=>{++plays;if(blocked)throw Error('playback denied');speech.paused=false};
const world=vm.createContext({
  document:{querySelector:select,querySelectorAll:()=>[],createElement:element},
  innerWidth:320,innerHeight:320,matchMedia:()=>({matches:true}),christmasCountdown:()=>clockLabel,
  setInterval(){},setTimeout(){},clearTimeout(){},Blob,AbortController,AudioContext:MockEffects,
  SpeechSynthesisUtterance:class {constructor(text){this.text=text}},
  speechSynthesis:{getVoices:()=>voices,speak(line){lines.push(line)},cancel(){}},
  URL:{createObjectURL(){urls.add('blob:voice');return 'blob:voice'},revokeObjectURL(url){urls.delete(url)}},
  async fetch(path,options){
    if(path==='/boot')return new Promise(()=>{});
    if(/^\/cue-[1-4]\.wav$/.test(path)){
      cueRequests.push(path);
      return {ok:true,arrayBuffer:async()=>Number(path[5])};
    }
    const body=JSON.parse(options.body);
    if(path==='/ask')return {ok:true,json:async()=>{
      questions.push(body);
      if(waiting)await waiting.promise;
      return {text:replyText,action:'noop',value:0,live:body.live};
    }};
    if(path==='/action')return {ok:true,json:async()=>{
      const {state,action,value}=body;
      if(action==='volume'||action==='scene')return {...state,[action]:value};
      if(action==='music')return {...state,music:value,playing:1};
      if(action==='play')return {...state,playing:value};
      if(action==='swipe')return {...state,scene:(state.scene+value+6)%6};
      if(action==='next')return {...state,scene:state.scene+1};
      if(action==='replay')return {...state,scene:0};
      return state;
    }};
    requests.push({path,body,signal:options.signal});
    if(pending)await pending.promise; // Return late even after abort.
    if(fail)throw Error('no sound');
    return {ok:true,blob:async()=>new Blob(['WAV'])};
  }
});
const run=code=>vm.runInContext(code,world);
run(fs.readFileSync(require.resolve('../sdk/ms_ui/theme.js'),'utf8'));
run(fs.readFileSync(require.resolve('../projects/christmas_ai/sim/app.js'),'utf8'));
run("boot={live:false};s={volume:48,scene:2,playing:1,music:0};gestures={reset(){}};audio()");
function toggle(label,checked){
  run("show('settings')");
  const input=switches.get(label);
  assert(input,label);
  input.checked=checked;input.onchange();
}
const flush=()=>new Promise(resolve=>setImmediate(resolve));
async function ask(){await run("ask('故事')");await flush()}

(async()=>{
  const style=select('#screen').style;
  const px=name=>Math.round(parseFloat(style['--size-'+name])*4.8);
  assert.deepEqual(['edge','days','status'].map(px),[24,208,160]);
  assert.equal(480-2*px('edge')-px('days')-px('status'),64);
  assert.equal(style['--color-gold'],run('msUI.colors.gold'));
  assert(run("icon('mic').includes(msUI.icons.mic)"));
  run('lightControl()');assert.equal(run('panel'),'lights');
  assert.equal(select('#sheet h2').textContent,'木屋灯光');run('closeSheet()');
  // No real permissions, recording or uploads. Advance just the hold timer.
  const talk=select('#talk'),pointer={isPrimary:true,button:0,pointerId:1};
  const tap=()=>talk.onclick({detail:1});
  const release=()=>talk.onpointerup({...pointer,type:'pointerup'});
  let hold,stopped=0;
  world.setTimeout=(fn,delay)=>{if(delay===420)hold=fn};
  world.navigator={mediaDevices:{async getUserMedia(){return {getTracks:()=>[{stop(){stopped++}}]}}}};
  run("bindSpeechKey($('#talk'),()=>show('chat'));live=true");
  talk.onpointerdown(pointer);release();tap();
  assert.equal(run('panel'),'chat');assert.equal(run('recording'),false);
  run('closeSheet()');
  talk.onpointerdown(pointer);run('stop(true)');hold();await flush();release();tap();
  assert.equal(stopped,0);assert.equal(run('recording'),false);assert.equal(run('panel'),'');
  talk.onpointerdown(pointer);hold();await flush();
  assert.equal(run('recording'),true);assert(talk.classList.contains('record'));
  talk.onpointercancel({...pointer,type:'pointercancel'});
  assert.equal(stopped,1);assert(!talk.classList.contains('record'));
  talk.onpointerdown(pointer);hold();await flush();release();tap();
  assert.equal(stopped,2);assert.equal(run('panel'),'');
  talk.onpointerdown(pointer);hold();release();tap();await flush();
  assert.equal(stopped,3);assert.equal(run('recording'),false);
  assert.equal(run('panel'),'');assert.equal(requests.length,0);
  run('live=false');
  const remaining=select('#remaining'),days=select('#days');
  assert.equal(remaining.hidden,true);assert.equal(days.textContent,'等待校时');
  for (const [day,clock] of [[5,'05:18:10'],[5,'05:18:09'],[364,'00:00:00']]) {
    clockLabel='距圣诞 '+day+'天 '+clock;
    run('time()');
    assert.equal(remaining.hidden,false);
    assert.equal(days.textContent,'距圣诞 '+day+'天');
    assert.equal(remaining.textContent,clock);
    assert.equal(remaining.textContent.length,8);
  }
  clockLabel='圣诞快乐';run('time()');
  assert.equal(remaining.hidden,true);assert.equal(days.textContent,'圣诞快乐');
  const voice='回答语音播报',live='使用智谱标准 API';
  run("show('settings')");
  assert.equal(switches.get(voice).checked,true);
  await ask();
  assert.equal(questions[0].scene,2);
  assert.equal(select('#stopStory').hidden,false);
  assert.equal(lines[0].voice,grandpa);assert.equal(lines[0].volume,.48);
  assert.equal(lines[0].text,replyText);assert.equal(music.paused,true);
  const staleEnd=lines[0].onend;
  voices=[remote,local];await ask();staleEnd();
  assert.equal(lines[1].voice,local);assert.equal(music.paused,true);
  lines[1].onend();assert.equal(music.paused,false);assert.equal(requests.length,0);
  assert.equal(select('#stopStory').hidden,true);
  await ask();toggle(voice,false);await ask();
  assert.equal(lines.length,3);assert.equal(music.paused,false);
  toggle(voice,true);

  voices=[remote,{...grandpa,lang:'en-US'}];await ask();
  assert.equal(requests[0].path,'/preview');assert.deepEqual(requests[0].body,{text:replyText});
  assert.equal(lines.length,3);assert.equal(speech.volume,.48);assert.equal(music.paused,true);
  reply.onclick();assert.equal(speech.paused,true);assert.equal(music.paused,false);assert.equal(urls.size,0);
  fail=true;await ask();fail=false;
  assert(reply.textContent.startsWith(replyText));assert.equal(music.paused,false);
  assert(requests.every(r=>r.path==='/preview'));

  run('boot.live=true');toggle(live,true);voices=[grandpa];await ask();
  assert.equal(select('#mode').textContent,'智谱在线');
  assert.equal(requests.at(-1).path,'/tts');assert.equal(music.paused,true);
  run('s.playing=0;audio()');speech.onended();
  assert.equal(music.paused,true);assert.equal(urls.size,0);
  run('s.playing=1;audio()');blocked=true;await ask();blocked=false;
  assert(reply.textContent.startsWith(replyText));assert.equal(music.paused,false);assert.equal(urls.size,0);

  const prior=plays;
  for(const cancel of [
    ()=>reply.onclick(),
    ()=>select('#stopStory').onclick(),
    ()=>{toggle(voice,false);toggle(voice,true)},
    ()=>{toggle(live,false);toggle(live,true)},
    ()=>run("apply('volume',0).then(()=>apply('volume',45))")
  ]){
    pending=Promise.withResolvers();await ask();await cancel();
    assert.equal(requests.at(-1).signal.aborted,true);
    pending.resolve();pending=null;await flush();
    assert.equal(plays,prior);assert.equal(urls.size,0);assert.equal(music.paused,false);
  }
  const before=requests.length;
  waiting=Promise.withResolvers();
  const late=ask();await flush();reply.onclick();waiting.resolve();waiting=null;await late;
  await run("apply('volume',0)");await ask();
  toggle(live,false);await ask();
  assert.equal(lines.length,3);assert.equal(requests.length,before);
  assert.equal(reply.textContent,replyText);
  console.log('Browser voice passed: local-only selection, preview, GLM, cancellation, mute, failure, music');

  // Use a fake audio clock. No host audio, microphone, or network calls.
  await run("apply('volume',48)");await run('beginCue(1)');
  assert.equal(cueRequests.length,0);
  const video=select('video');
  run("unlockCues()");
  await run("beginCue(1)");
  assert.equal(sources.length,0);
  video.currentTime=.13;video.onplaying();video.onplaying();
  assert.equal(sources.length,1);assert.equal(sources[0].offset,.13);
  assert.equal(sources[0].gain.value,.48);assert.equal(music.paused,false);
  await run("apply('volume',25)");
  assert.equal(sources[0].gain.value,.25);
  video.onwaiting();assert(sources[0].stopped);
  video.currentTime=3.1;video.onplaying();
  assert.equal(sources[1].offset,3.1);
  run('recording=true;audio()');
  assert(sources[1].stopped);assert.equal(music.paused,true);
  await run('beginCue(2)');
  run('recording=false;audio()');video.onplaying();
  assert.equal(sources.length,2);assert.equal(music.paused,false);
  decoding=Promise.withResolvers();
  const lateCue=run('beginCue(2)');video.currentTime=0;video.onplaying();
  run('clearCue()');decoding.resolve();await lateCue;
  assert.equal(sources.length,2);
  await run('beginCue(2)');video.currentTime=1.3;video.onplaying();
  assert.equal(sources.length,2);
  await run('beginCue(2)');video.currentTime=0;video.onplaying();
  assert.equal(sources[2].buffer.id,2);
  await ask();assert(sources[2].stopped);lines.at(-1).onend();
  await run('beginCue(1)');video.onplaying();
  await run("apply('volume',0)");assert(sources[3].stopped);
  await run('beginCue(1)');video.onplaying();await run("apply('volume',48)");
  assert.equal(sources.length,4);assert.equal(music.paused,false);
  assert.deepEqual(cueRequests,['/cue-1.wav','/cue-2.wav']);
  console.log('Browser effects passed: start, offset, buffering, music, voice, recording, mute, late decode');

  // A fresh page can decode locally while the browser blocks playback until input.
  sources.length=cueRequests.length=0;
  let activated=false;
  world.AudioContext=class extends MockEffects {
    state='suspended';
    async resume(){if(activated)this.state='running'}
  };
  world.Image=class {};
  world.matchMedia=()=>({matches:false});
  const stage=select('#stage');
  select('#strip').animate=()=>({finished:Promise.resolve(),cancel(){}});
  const pointerAt=x=>({...pointer,clientX:x,clientY:150});
  const playing=async(offset=0)=>{video.currentTime=offset;video.onplaying();await flush()};
  const next=async()=>{video.onended();await run('queue');await playing()};
  const replay=async()=>{await run("apply('replay')");await playing()};
  run(`effects=undefined;cueBuffers.clear();closeSheet();
       boot.opening=[3,4,0,0,0,0];boot.matrix=[[Array(16).fill(0)]];
       s={...s,scene:0,pattern:0,playing:0,brightness:100};audio();
       gestures=bindSceneGestures();playScene()`);
  await playing(0.5);
  assert.deepEqual(cueRequests,['/cue-3.wav','/cue-4.wav']);
  assert.equal(sources.length,0);
  video.currentTime=1.8;activated=true;run('unlockCues()');await flush();
  assert.equal(sources.length,1);assert.equal(sources[0].buffer.id,3);
  assert.equal(sources[0].offset,1.8);assert.equal(sources[0].gain.value,.48);
  stage.onpointerdown(pointerAt(200));stage.onpointermove(pointerAt(180));
  assert(sources[0].stopped);
  video.currentTime=2.4;stage.onpointerup(pointerAt(180));await flush();
  assert.equal(sources.length,2);assert.equal(sources[1].offset,2.4);
  sources[1].onended();await next();  // audio finishes a few ms before the film
  assert.equal(sources[2].buffer.id,4);assert.equal(sources[2].offset,0);
  await next();assert.equal(run('s.scene'),2);assert(sources[2].stopped);
  assert.equal(sources.length,3);assert.equal(run('s.playing'),0);assert.equal(run('s.music'),0);
  // Neither arriving by chapter nor swiping into the second scene starts music.
  await run("apply('scene',0)");await playing();await next();
  assert.equal(sources.length,3);
  await replay();assert.equal(sources.at(-1).buffer.id,3);
  await run("apply('swipe',1)");await playing();
  assert.equal(sources.length,4);assert(sources.at(-1).stopped);
  await replay();await run("apply('music',2)");assert(sources.at(-1).stopped);
  await replay();await next();assert.equal(sources.length,5);
  assert.equal(run('s.music'),2);assert.equal(music.paused,false);
  await run("apply('play',0)");
  for(const interrupt of [
    async()=>{await run("apply('volume',0)");await run("apply('volume',48)")},
    async()=>{await ask();lines.at(-1).onend()},
    async()=>{
      run('live=true');talk.onpointerdown(pointer);hold();await flush();
      assert.equal(run('recording'),true);release();tap();run('live=false');
    }
  ]){
    await replay();const first=sources.at(-1);
    assert.equal(first.buffer.id,3);assert(!first.stopped);
    await interrupt();assert(first.stopped);
    await next();assert.equal(run('s.scene'),1);assert.equal(sources.at(-1),first);
  }
  // Input may arrive after the whole first phrase, or after both films.
  const beforeUnlock=sources.length;
  activated=false;run("effects.state='suspended'");
  await replay();await next();
  assert.equal(sources.length,beforeUnlock);
  video.currentTime=3.2;activated=true;run('unlockCues()');await flush();
  assert.equal(sources.at(-1).buffer.id,4);assert.equal(sources.at(-1).offset,3.2);
  await next();assert(sources.at(-1).stopped);
  activated=false;run("effects.state='suspended'");
  await replay();await next();await next();
  activated=true;run('unlockCues()');await flush();
  assert.equal(sources.length,beforeUnlock+1);
  assert.deepEqual(cueRequests,['/cue-3.wav','/cue-4.wav']);
  console.log('Browser opening passed: late unlock, rollback, two parts, cabin, replay, jumps, song, mute, speech, mic');
})().catch(error=>{console.error(error);process.exitCode=1});
