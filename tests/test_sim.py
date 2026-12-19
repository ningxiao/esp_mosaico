"""Exercise the simulator with the actual C library and in-memory HTTP exchanges."""

import importlib.util
import io
import json
import subprocess
import tempfile
import unittest
import wave
from http.client import parse_headers
from contextlib import ExitStack
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "projects/christmas_ai/sim/service.py"
THEME = ROOT / "sdk/ms_ui/theme.js"
spec = importlib.util.spec_from_file_location("theatre_service", SOURCE)
sim = importlib.util.module_from_spec(spec)
# Import the adapter without even checking the developer's local .env file.
with (
    patch.object(Path, "exists", return_value=False),
    patch.object(Path, "read_text", side_effect=AssertionError),
):
    spec.loader.exec_module(sim)

KEY = "fictional-simulator-credential"
ADDRESS = "127.0.0.1:8731"


def encoded(payload):
    return json.dumps(payload, ensure_ascii=False).encode()


def recording(rate=16000, frames=3200, channels=1):
    stream = io.BytesIO()
    with wave.open(stream, "wb") as writer:
        writer.setparams((channels, 2, rate, frames, "NONE", ""))
        writer.writeframes(b"\x01\x00" * frames * channels)
    return stream.getvalue()


def serve(path, body=None, **headers):
    """Let BaseHTTPRequestHandler parse the headers and frame its response without a port."""
    method = "GET" if body is None else "POST"
    raw = body if isinstance(body, bytes) else encoded(body) if body is not None else b""
    fields = {
        "Host": ADDRESS,
        "Origin": "http://" + ADDRESS,
        "X-Theatre": "1",
        "Content-Length": str(len(raw)),
        **headers,
    }
    head = "".join(f"{key}: {value}\r\n" for key, value in fields.items() if value is not None)
    request = f"{method} {path} HTTP/1.0\r\n{head}\r\n".encode() + raw
    response = io.BytesIO()
    sock = SimpleNamespace(makefile=lambda *_: io.BytesIO(request), sendall=response.write)
    sim.Host(sock, ("127.0.0.1", 0), SimpleNamespace(server_port=8731))
    response.seek(0)
    status = int(response.readline().split()[1])
    return status, parse_headers(response), response.read()


class Simulator(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch.object(sim, "ENV", {"GLM_API_KEY": KEY}))
        stack.enter_context(patch.object(sim, "LIVE", False))
        self.https = stack.enter_context(patch.object(sim.http.client, "HTTPSConnection"))
        self.conn = self.https.return_value
        self.reply = self.conn.getresponse.return_value
        self.reply.status = 200

    def api(self, path, payload=None, expected=200):
        status, headers, data = serve(path, payload)
        self.assertEqual(status, expected)
        self.assertEqual(headers["Cache-Control"], "no-store")
        self.assertEqual(headers["Content-Type"], "application/json")
        self.assertNotIn(KEY.encode(), data)
        return json.loads(data)

    def test_boot_and_choreography(self):
        boot = self.api("/boot")
        self.assertFalse(boot["live"])
        self.assertEqual(len(boot["songs"]), 4)
        self.assertEqual(boot["opening"], [3, 4, 0, 0, 0, 0])
        self.assertEqual(boot["cues"][0][1], 0)  # A manual cut never starts the intro.
        self.assertEqual(boot["cues"][1][2], 0)
        self.assertEqual(boot["cues"][2][3], 1)
        self.assertEqual(boot["cues"][3][3], 0)
        for previous in (3, 4, 5):
            self.assertEqual(boot["cues"][previous][2], 2)
        self.assertEqual(len(boot["names"]), 28)
        matrix = boot["matrix"]
        self.assertEqual(len({tuple(frames[0]) for frames in matrix}), 28)
        self.assertTrue(all(len(frame) == 16 for frames in matrix for frame in frames))
        state = boot["state"]
        self.assertEqual(state["scene"], 0)
        for action, scene in [
            ("next", 1),
            ("next", 2),
            ("next", 2),
            ("outside", 3),
            ("next", 4),
            ("home", 2),
            ("jiangnan", 5),
            ("next", 5),
            ("home", 2),
            ("replay", 0),
        ]:
            state = self.api("/action", {"action": action, "state": state})
            self.assertEqual(state["scene"], scene)
        self.https.assert_not_called()

    def test_swipe_wraps_and_preserves_controls(self):
        state = dict(self.api("/action", {}), lights=0, fire=0, pattern=27,
                     brightness=61, music=3, playing=1, volume=29)
        for direction, scenes in [(1, [1, 2, 3, 4, 5, 0]), (-1, [5, 4, 3, 2, 1, 0])]:
            for scene in scenes:
                result = self.api("/action", {"state": state, "action": "swipe", "value": direction})
                self.assertEqual(result, {**state, "scene": scene})
                state = result
        for value in [0, 2, -2, True, 1.0, "1", 2**32 + 1, -(2**32) - 1]:
            with self.subTest(value=value):
                self.api("/action", {"action": "swipe", "value": value}, 400)
        for scene in [-1, 6]:
            self.api("/action", {"state": dict(state, scene=scene), "action": "swipe", "value": -1}, 400)
        self.https.assert_not_called()

    def test_swipe_pointer_events(self):
        """Reduced motion still supports all original gestures, without starting an animation."""
        script = """
        const assert=require('node:assert/strict'), vm=require('node:vm'), fs=require('node:fs');
        let width=480;
        const video={getBoundingClientRect:()=>({width}),setPointerCapture(){}};
        const dummy={style:{setProperty(){}},classList:new Set(),getContext:()=>new Proxy({},{get:()=>()=>{}})};
        dummy.classList.contains=c=>dummy.classList.has(c);
        dummy.classList.toggle=(c,on)=>on?dummy.classList.add(c):dummy.classList.delete(c);
        const actions=[];
        const world=vm.createContext({
          document:{querySelector:q=>q==='video'||q==='#stage'?video:dummy,querySelectorAll:()=>[]},
          innerWidth:480,innerHeight:480,fetch:()=>new Promise(()=>{}),matchMedia:()=>({matches:true}),
          setInterval(){},christmasCountdown(){},record:(a,v=0)=>actions.push([a,v])
        });
        const run=code=>vm.runInContext(code,world);
        run(fs.readFileSync(process.argv[1],'utf8'));
        run(fs.readFileSync(process.argv[2],'utf8'));
        run("s={scene:5};apply=record;wake=()=>{};bindSceneGestures()");
        const event=(x,y,id=1)=>({clientX:x,clientY:y,pointerId:id,isPrimary:id===1,button:0});
        function drag(dx,dy,end='pointerup'){
          video.onpointerdown(event(220,180));
          const up=event(220+dx,180+dy);
          video.onpointermove(up);
          video['on'+end](up);
          video.onlostpointercapture(up);
          video.onclick({});
        }
        drag(-60,40);drag(60,-40);
        assert.deepEqual(actions.splice(0),[['swipe',1],['swipe',-1]]);
        drag(59,0);drag(60,41);drag(0,120);drag(-100,0,'pointercancel');drag(150,0,'lostpointercapture');
        run("panel='settings'");drag(-120,0);run("panel=''");
        assert.deepEqual(actions.splice(0),[]);
        width=320;drag(-40,0);drag(2,2);
        assert.deepEqual(actions.splice(0),[['swipe',1]]);
        assert(dummy.classList.has('quiet'));dummy.classList.clear();
        for(const scene of [3,4]){run('s.scene='+scene);drag(0,0)}
        assert.deepEqual(actions.splice(0),[['home',0],['home',0]]);
        run('s.scene=0');
        video.onpointerdown(event(220,110));video.onpointerdown(event(210,114,2));
        video.onpointerup(event(80,110));video.onclick({});
        video.onpointerdown(event(240,240));video.onpointermove(event(170,240));
        video.onpointerup(event(240,240));video.onclick({});
        video.onpointerdown(event(260,240));video.onended();video.onpointerup(event(40,240));video.onclick({});
        video.onended();
        assert.deepEqual(actions,[['swipe',1],['next',0]]);
        """
        subprocess.run(["node", "-e", script, str(THEME), str(SOURCE.with_name("app.js"))], check=True, timeout=10)

    def test_follow_and_settle(self):
        """Control animation completion separately from the local action queue."""
        script = """
        const assert=require('node:assert/strict'), vm=require('node:vm'), fs=require('node:fs');
        const elements=new Map(), actions=[], animations=[];
        function select(q){
          if(!elements.has(q)){
            const classes=new Set();
            elements.set(q,{
              style:{setProperty(){}},classList:{add:c=>classes.add(c),remove:c=>classes.delete(c),
                toggle:(c,on)=>on?classes.add(c):classes.delete(c),contains:c=>classes.has(c)},
              querySelector:k=>select(q+' '+k),querySelectorAll:()=>[],replaceChildren(img){this.firstChild=img},
              getContext:()=>new Proxy({},{get:()=>()=>{}}),setAttribute(k,v){this[k]=v},removeAttribute(k){delete this[k]},setPointerCapture(){},
              getBoundingClientRect:()=>({width:480}),play:()=>Promise.resolve()
            });
          }
          return elements.get(q);
        }
        const stage=select('#stage'),strip=select('#strip'),video=select('video');
        strip.animate=(frames,options)=>{
          const {promise,resolve}=Promise.withResolvers();
          const animation={frames,options,finished:promise,finish:resolve,cancel:resolve};
          animations.push(animation);return animation;
        };
        let fail=false;
        const world=vm.createContext({
          document:{querySelector:select,querySelectorAll:()=>[]},Image:class{},
          innerWidth:480,innerHeight:480,fetch:()=>new Promise(()=>{}),matchMedia:()=>({matches:false}),
          setInterval(){},setTimeout(){},clearTimeout(){},christmasCountdown(){},request:async(path,{state,action,value})=>{
            actions.push([action,value]);
            if(fail)throw Error('failed');
            return {...state,scene:(state.scene+(action==='next'?1:value)+6)%6};
          }
        });
        const run=code=>vm.runInContext(code,world);
        run(fs.readFileSync(process.argv[1],'utf8'));
        run(fs.readFileSync(process.argv[2],'utf8'));
        run("s={scene:5,brightness:80,lights:0};post=request;wake=()=>{};draw=()=>{};gestures=bindSceneGestures();playScene()");
        const event=(x,y=180)=>({clientX:x,clientY:y,pointerId:1,isPrimary:true,button:0});
        const down=()=>stage.onpointerdown(event(250)),move=(x,y)=>stage.onpointermove(event(x,y));
        const up=x=>{stage.onpointerup(event(x));stage.onlostpointercapture(event(x));stage.onclick({})};
        const flush=()=>new Promise(resolve=>setImmediate(resolve));
        (async()=>{
          assert.equal(select('#picture .still').firstChild.src,'startdim.jpg');
          const arrival=select('#next .still').firstChild;
          assert.equal(arrival.src,'start0.jpg');
          down();move(10);
          assert.equal(strip.style.transform,'translate3d(-50%,0,0)');
          assert.equal(select('#next').style.filter,'brightness(0.8)');
          move(370);assert.equal(strip.style.transform,'translate3d(25%,0,0)');
          assert.equal(actions.length,0);
          move(220);up(220);
          assert.equal(animations[0].frames[1].transform,'translate3d(0%,0,0)');
          animations[0].finish();await flush();
          assert.equal(strip.style.transform,'');assert.equal(actions.length,0);
          down();move(10);up(10);video.onended();await flush();
          assert.equal(run('s.scene'),5);
          assert.equal(animations[1].frames[0].transform,'translate3d(-50%,0,0)');
          assert.equal(animations[1].frames[1].transform,'translate3d(-100%,0,0)');
          assert.equal(animations[1].options.duration,200);
          animations[1].finish();await flush();
          assert.equal(run('s.scene'),0);assert.deepEqual(actions.splice(0),[['swipe',1]]);
          assert.equal(strip.style.transform,'');assert.equal(video.src,'0.mp4');
          assert.equal(select('#picture .still').firstChild,arrival);
          assert(select('#picture').classList.contains('loading'));
          video.readyState=2;video.onloadeddata();assert(!select('#picture').classList.contains('loading'));
          down();move(370);stage.onpointercancel(event(0));up(370);
          assert.equal(animations[2].frames[1].transform,'translate3d(0%,0,0)');
          animations[2].finish();await flush();
          down();move(230,370);stage.onpointerup(event(230,370));
          assert.equal(animations.length,3);assert.equal(actions.length,0);
          down();move(400);up(400);await flush();down();await flush();
          assert.equal(run('s.scene'),5);
          move(130);up(130);animations[4].finish();await flush();
          assert.equal(run('s.scene'),0);assert.deepEqual(actions.splice(0),[['swipe',-1],['swipe',1]]);
          fail=true;down();move(100);up(100);await flush();
          assert.equal(strip.style.transform,'');assert.equal(run('s.scene'),0);
          assert(!strip.classList.contains('moving'));
          fail=false;actions.length=0;video.onended();down();move(100);up(100);await flush();
          assert.deepEqual(actions,[['next',0]]);assert.equal(run('s.scene'),1);
          down();move(100);
          assert.equal(select('#next .matrix').hidden,false);
          assert.equal(select('#next .flame').style.opacity,1);
          assert.equal(select('#next').style.filter,'brightness(0.384)');
          run('gestures.reset(true)');up(100);await flush();
          assert.equal(strip.style.transform,'');assert.equal(actions.length,1);

          // Neither previews nor rollbacks may start the next scene's audio.
          const cues=[];
          world.beginCue=id=>{if(id)cues.push(id)};
          run("boot={cues:{2:{3:1},3:{2:2}}};s.scene=2;playScene()");
          assert.equal(select('#picture .matrix').hidden,false);
          down();move(210);up(210);animations.at(-1).finish();await flush();
          assert.deepEqual(cues,[]);
          down();move(10);up(10);await flush();assert.deepEqual(cues,[]);
          animations.at(-1).finish();await flush();
          assert.deepEqual(cues,[1]);assert.equal(select('#picture .matrix').hidden,true);
          assert.equal(select('#dock').hidden,true);assert.equal(select('.back').hidden,false);
          down();move(320);up(320);animations.at(-1).finish();await flush();
          assert.deepEqual(cues,[1,2]);assert.equal(select('#dock').hidden,false);
          assert.equal(select('.back').hidden,true);

          // An opt-in walk carries the chosen motif through automatic cuts.
          // This fake backend only exposes the ordinary, local scene actions.
          world.request=async(path,{state,action,value})=>{
            assert.equal(path,'action');
            if(action==='pattern'||action==='lights')return {...state,[action]:value};
            const scene={home:2,outside:3,next:state.scene===4?2:4,jiangnan:5,swipe:state.scene+value}[action];
            assert.notEqual(scene,undefined);
            return {...state,scene};
          };
          run("post=request;s.lights=1;boot.names=['树','爱心'];playScene()");
          const label=()=>select('#wish span').textContent;
          assert.equal(label(),'送一盏心愿灯');
          const send=()=>run("apply('outside',1,null,'send')");
          await send();
          assert.equal(run('s.scene'),3);assert.equal(run('s.pattern'),1);
          assert(select('#wishNote').textContent.includes('爱心'));
          video.onended();await flush();
          assert.equal(run('s.scene'),4);assert.equal(label(),'去江南放灯');
          await run('followWish()');
          assert.equal(run('s.scene'),5);assert.equal(video.src,'dim.mp4');
          assert.equal(label(),'点亮心愿灯');
          const bulb=select('#bulb'),back=select('#outdoor');
          assert.equal(bulb.hidden,true);
          assert.equal(back['aria-label'],'返回木屋');
          assert.equal(back.innerHTML,run("icon('back')"));
          await run('lightControl()');
          assert.equal(run('s.lights'),0);
          await run("apply('pattern',0)");
          assert.equal(run('wish.pattern'),0);assert.equal(run('s.lights'),0);
          assert.equal(label(),'点亮心愿灯');assert.equal(bulb.hidden,true);
          await run("apply('pattern',1)");
          await run('followWish()');
          assert.equal(run('s.pattern'),1);assert.equal(video.src,'5.mp4');
          assert(select('#wishNote').textContent.includes('照亮你回家的路'));
          assert.equal(run('wish'),null);
          assert.equal(bulb.hidden,false);assert.equal(bulb['aria-pressed'],'true');
          assert.equal(bulb['aria-label'],'关闭花灯');
          video.currentTime=2.5;
          await run('lightControl()');
          assert.equal(video.src,'dim.mp4');assert.equal(video.currentTime,2.5);
          assert.equal(run('panel'),'');assert.equal(bulb['aria-pressed'],'false');
          assert.equal(bulb['aria-label'],'点亮花灯');
          await run('lightControl();lightControl();lightControl()');
          assert.equal(video.src,'5.mp4');assert.equal(bulb['aria-pressed'],'true');
          await run("apply('home')");assert.equal(run('wish'),null);
          assert.equal(bulb['aria-label'],'灯光控制');assert.equal(bulb['aria-pressed'],undefined);
          // One fireworks clip only, then return even on a guided walk.
          await send();video.onended();await flush();
          assert.equal(video.loop,false);assert.equal(run('s.scene'),4);
          video.onended();await flush();
          assert.equal(run('s.scene'),2);assert.equal(run('wish'),null);
          assert.equal(video.loop,true);
          // Returning or swiping early cancels the trip and restores the old light.
          await send();video.onended();await flush();
          await run('followWish()');
          await run("apply('home')");
          assert.equal(run('s.lights'),1);assert.equal(label(),'送一盏心愿灯');
          await send();await run("apply('swipe',1)");
          assert.equal(run('wish'),null);assert.equal(select('#journey').hidden,true);
          await run("apply('home')");await send();video.onended();await flush();
          world.request=async(path,{state,action})=>{
            if(action==='lights')return {...state,lights:0};
            throw Error('connection lost');
          };
          run('post=request');await run('followWish()');
          assert.equal(run('s.scene'),4);assert.equal(run('s.lights'),1);
          assert.equal(label(),'去江南放灯');
        })().catch(e=>{console.error(e);process.exitCode=1});
        """
        subprocess.run(["node", "-e", script, str(THEME), str(SOURCE.with_name("app.js"))], check=True, timeout=10)

    def test_action_preserves_other_controls(self):
        state = self.api("/action", {})
        for key, value in [
            ("music", 3),
            ("pattern", 27),
            ("lights", 0),
            ("fire", 0),
            ("brightness", 15),
            ("volume", 0),
            ("play", 0),
        ]:
            result = self.api("/action", {"state": state, "action": key, "value": value})
            expected = dict(state)
            expected["playing" if key == "play" else key] = value
            if key == "music":
                expected["playing"] = 1
            self.assertEqual(result, expected)
            state = result
        for bad in [
            {"state": {"scene": 2}},
            {"state": dict(state, scene=6)},
            {"action": "fire", "value": True},
            {"action": "outside", "value": 1},
            {"action": "brightness", "value": 14},
            {"action": "pattern", "value": 28},
            {"action": "music", "value": -1},
            {"action": "volume", "value": 100.3},
        ]:
            with self.subTest(payload=bad):
                self.assertIn("error", self.api("/action", bad, 400))

    def test_local_intents_without_network(self):
        for text, action, value in [
            ("关掉壁炉", "fire", 0),
            ("开灯", "lights", 1),
            ("看烟花", "fireworks", 0),
            ("去江南灯会", "jiangnan", 0),
            ("亮度调至1", "brightness", 15),
            ("亮度180", "brightness", 100),
            ("显示爱心", "pattern", 1),
            ("点阵雪人", "pattern", 6),
            ("点阵木屋", "pattern", 22),
            ("播放平安夜", "music", 3),
            ("暂停音乐", "play", 0),
            ("讲个故事", "noop", 0),
        ]:
            with self.subTest(text=text):
                response = self.api("/ask", {"text": text, "live": True})
                self.assertEqual((response["action"], response["value"]), (action, value))
                self.assertFalse(response["live"])
                self.assertTrue(response["text"].strip())
        self.api("/ask", {"text": "  "}, 400)
        self.api("/tts", {"text": "晚安"}, 400)
        self.api("/asr", recording(), 400)
        sim.LIVE = True
        self.assertFalse(self.api("/ask", {"text": "回家", "live": False})["live"])
        self.assertFalse(self.api("/ask", {"text": "回家", "live": "false"})["live"])
        self.https.assert_not_called()

    def test_jiangnan_lights_and_motif_preserve_scene(self):
        panel = self.api("/action", {"action": "jiangnan"})
        self.assertEqual(panel["scene"], 5)
        for action, value in (("lights", 0), ("pattern", 27), ("lights", 1)):
            result = self.api("/action", {"state": panel, "action": action, "value": value})
            self.assertEqual(result, {**panel, action: value})
            panel = result
        self.api("/action", {"state": panel, "action": "jiangnan", "value": 1}, 400)
        self.https.assert_not_called()

    def test_static_routes_and_range_playback(self):
        for path in ["/", "/style.css", "/app.js", "/ms-ui.js", "/calendar.js"]:
            status, headers, content = serve(path + "?preview=1")
            self.assertEqual(status, 200)
            self.assertEqual(headers["Cross-Origin-Resource-Policy"], "same-origin")
            self.assertGreater(len(content), 0)
        self.assertEqual(serve("/ms-ui.js")[2], THEME.read_bytes())
        html = serve("/")[2]
        self.assertLess(html.index(b'src="/ms-ui.js"'), html.index(b'src="app.js"'))
        # Protect all path tests from touching non-fixture files, even on regressions.
        with patch.object(Path, "read_bytes", side_effect=AssertionError):
            for path in ["/.env", "/service.py", "/sdk/ms_ui/theme.js", "/ms-ui.js/extra", "/media/snow.bin", "/6.mp4", "/4.wav", "/README.md",
                         "/start6.jpg", "/startdim.mp4", "/start0.mp4", "/cue-0.wav", "/cue-5.wav"]:
                self.assertEqual(serve(path)[0], 404)
        with tempfile.TemporaryDirectory() as directory:
            media = Path(directory)
            (media / "0.mp4").write_bytes(b"abcdefgh")
            with patch.object(sim, "MEDIA", media):
                for stem in (*range(6), "dim"):
                    path = f"start{stem}.jpg"
                    (media / path).write_bytes(b"poster")
                    status, headers, data = serve("/" + path)
                    self.assertEqual((status, headers["Content-Type"], data), (200, "image/jpeg", b"poster"))
                code, headers, part = serve("/0.mp4", Range="bytes=2-5")
                self.assertEqual((code, headers["Content-Range"], part), (206, "bytes 2-5/8", b"cdef"))
                self.assertEqual(serve("/0.mp4", Range="bytes=8-")[0], 416)
        for number in range(4):
            status, headers, song = serve(f"/{number}.wav")
            self.assertEqual((status, headers["Content-Type"]), (200, "audio/wav"))
            with wave.open(io.BytesIO(song)) as wav:
                self.assertEqual(wav.getparams()[:3], (1, 2, 24000))
                self.assertGreater(wav.getnframes(), 24000)
        for number in (1, 2, 3, 4):
            path = f"/cue-{number}.wav"
            status, headers, data = serve(path)
            self.assertEqual((status, headers["Content-Type"]), (200, "audio/wav"))
            with wave.open(io.BytesIO(data)) as wav:
                self.assertEqual(wav.getparams()[:3], (1, 2, 24000))
                self.assertEqual(wav.getnframes(), sim.core.cue_length(number))
                if number in (3, 4):
                    video_seconds = sim.core.scene_frames(number - 3) / 18
                    duration = wav.getnframes() / wav.getframerate()
                    self.assertLessEqual(duration, video_seconds)
                    self.assertGreater(duration, video_seconds - 0.1)
                self.assertTrue(any(wav.readframes(wav.getnframes())))
            self.assertEqual(serve(path, Range="bytes=0-43")[2], data[:44])
        self.https.assert_not_called()

    def test_local_request_contract(self):
        self.assertEqual(serve("/boot", Host="theatre.invalid")[0], 403)
        for headers in [{"Origin": None}, {"Origin": "https://example.invalid"}, {"X-Theatre": None}]:
            self.assertEqual(serve("/action", {}, **headers)[0], 403)
        for size in (0, 500001):
            self.assertEqual(serve("/action", {}, **{"Content-Length": size})[0], 413)
        self.assertEqual(serve("/missing", {})[0], 404)

    def test_main_controls_and_media_permissions(self):
        status, headers, html = serve("/")
        self.assertEqual(status, 200)
        self.assertEqual(headers["Permissions-Policy"], "camera=(), microphone=(self)")
        hud = html.split(b'<div id="hud">')[1].split(b'<div id="journey"')[0]
        self.assertIn(b'id="countdown"', hud)
        self.assertIn(b'id="deviceStatus"', hud)
        self.assertEqual(hud.count(b"<button"), 1)
        self.assertIn(b'id="talk"', html)
        self.assertIn(b'id="bulb"', html)
        self.assertIn(b'id="matrix"', html)
        self.https.assert_not_called()

    def test_chat_and_reasoning_only_return_final_answer(self):
        sim.LIVE = True
        command = {"text": "为你点亮壁炉", "action": "fire", "value": 1}
        message = {"content": json.dumps(command), "reasoning_content": "private reasoning"}
        self.reply.read.return_value = encoded({"choices": [{"message": message}]})
        for deep, model in [(False, "glm-4-flash-250414"), (True, "glm-5.3-flash")]:
            answer = self.api("/ask", {"text": "点燃壁炉", "live": True, "deep": deep})
            self.assertEqual(answer, dict(command, live=True))
            self.assertEqual(self.https.call_args.args[0], "open.bigmodel.cn")
            method, path, body, headers = self.conn.request.call_args.args
            self.assertEqual((method, path), ("POST", "/api/paas/v4/chat/completions"))
            self.assertEqual(headers["Authorization"], "Bearer " + KEY)
            request = json.loads(body)
            self.assertEqual(request["model"], model)
            self.assertNotIn("thinking", request)
            self.assertEqual(request["messages"][-1]["content"], "点燃壁炉")
        self.assertEqual(self.conn.close.call_count, 2)

    def test_stories_follow_the_current_scene_without_running_commands(self):
        answers = set()
        for scene in range(6):
            answer = self.api("/ask", {"text": "讲个烟花和雪人的故事", "scene": scene})
            self.assertEqual((answer["action"], answer["value"]), ("noop", 0))
            self.assertTrue(110 <= len(answer["text"]) <= 145)
            self.assertIn(answer["text"], sim.PREVIEW_LINES)
            answers.add(answer["text"])
        self.assertEqual(len(answers), 6)
        sim.LIVE = True
        for invalid in (-1, 6, 1.0, False, "4", None):
            self.api("/ask", {"text": "讲故事", "scene": invalid, "live": True}, 400)
        self.https.assert_not_called()
        story = sim.STORIES[5]
        content = json.dumps({"action": "outside", "value": 0, "text": story})
        self.reply.read.return_value = encoded({"choices": [{"message": {"content": content}}]})
        answer = self.api("/ask", {"text": "讲个故事", "scene": 5, "live": True})
        self.assertEqual(answer, {"text": story, "action": "noop", "value": 0, "live": True})
        system = json.loads(self.conn.request.call_args.args[2])["messages"][0]["content"]
        self.assertIn("江南灯会", system)
        self.assertIn("110至145字", system)

    def test_reject_invalid_model_results_and_sanitize_errors(self):
        sim.LIVE = True
        query = {"text": "讲故事", "live": True}
        for action, value in [("next", 0), ("swipe", 1), ("swipe", -1),
                              ("fire", 2), ("volume", True), ("music", 4)]:
            content = json.dumps({"action": action, "value": value, "text": "ok"})
            self.reply.read.return_value = encoded({"choices": [{"message": {"content": content}}]})
            self.assertIn("error", self.api("/ask", query, 400))
        for status, data in [(401, KEY.encode()), (429, b""), (200, b"x" * 4000001)]:
            self.reply.status, self.reply.read.return_value = status, data
            self.assertEqual(self.api("/ask", query, 502)["status"], status)
        self.reply.status = 403
        self.reply.read.return_value = encoded({"error": {"code": "1301", "message": KEY}})
        self.assertEqual(self.api("/ask", query, 502)["code"], "1301")
        self.reply.status, self.reply.read.return_value = 200, b"{"
        self.assertIn("error", self.api("/ask", query, 400))
        self.reply.read.side_effect = TimeoutError(KEY)
        self.assertIn("error", self.api("/ask", query, 400))
        self.conn.close.assert_called()

    def test_voice_input_and_playback(self):
        sim.LIVE = True
        for bad in [
            b"bad wave",
            recording(rate=24000),
            recording(channels=2),
            recording(frames=240001),
            recording(frames=0),
            recording()[:-10],
        ]:
            self.api("/asr", bad, 400)
        self.api("/tts", {"text": "  "}, 400)
        self.https.assert_not_called()
        self.reply.read.return_value = encoded({"text": "出门堆雪人"})
        audio = recording()
        self.assertEqual(self.api("/asr", audio), {"text": "出门堆雪人"})
        _, path, body, headers = self.conn.request.call_args.args
        self.assertEqual(path, "/api/paas/v4/audio/transcriptions")
        self.assertTrue(headers["Content-Type"].startswith("multipart/form-data; boundary="))
        self.assertIn(b"glm-asr-2512", body)
        self.assertIn(audio, body)
        output = recording(rate=24000)
        self.reply.read.return_value = output
        code, headers, audio = serve("/tts", {"text": "下雪了"})
        self.assertEqual((code, headers["Content-Type"], audio), (200, "audio/wav", output))
        _, path, body, _ = self.conn.request.call_args.args
        self.assertEqual(path, "/api/paas/v4/audio/speech")
        self.assertEqual(json.loads(body)["input"], "下雪了")
        self.assertEqual(json.loads(body)["model"], "glm-tts")
        self.assertEqual(json.loads(body)["voice"], "xiaochen")
        self.assertEqual(json.loads(body)["response_format"], "wav")
        sim.ENV["GLM_TTS_VOICE"] = "tongtong"
        self.assertEqual(serve("/tts", {"text": "晚安"})[0], 200)
        self.assertEqual(json.loads(self.conn.request.call_args.args[2])["voice"], "tongtong")
        self.reply.read.return_value = b"not audio"
        self.api("/tts", {"text": "下雪了"}, 400)

    def test_offline_preview_only_speaks_fixed_lines(self):
        line = self.api("/ask", {"text": "故事"})["text"]
        audio = recording(22050)
        sim.preview.cache_clear()
        self.addCleanup(sim.preview.cache_clear)
        with patch.object(sim.sys, "platform", "darwin"), patch.object(sim.subprocess, "run") as say:
            self.api("/preview", {"text": "自定义请求"}, 400)
            say.assert_not_called()
            def synth(args, **kwargs):
                self.assertEqual(args[-1], line)
                Path(args[args.index("-o") + 1]).write_bytes(audio)
            say.side_effect = synth
            for _ in range(2):
                code, headers, body = serve("/preview", {"text": line})
                self.assertEqual((code, headers["Content-Type"], body), (200, "audio/wav", audio))
            say.assert_called_once()
            say.side_effect = OSError()
            self.api("/preview", {"text": sim.local("灯会")[2]}, 400)
        self.https.assert_not_called()

    def test_weather_uses_no_glm_auth(self):
        sim.LIVE = True
        sim.ENV.update(WEATHER_LAT="91", WEATHER_LON="0")
        self.api("/weather", {}, 400)
        self.https.assert_not_called()
        sim.ENV["WEATHER_LAT"] = "50"
        self.reply.read.return_value = encoded({"current": {"temperature_2m": -5, "weather_code": 71}})
        forecast = self.api("/weather", {})
        self.assertEqual((forecast["temp"], forecast["code"]), (-5, 71))
        self.assertEqual(self.https.call_args.args[0], "api.open-meteo.com")
        method, _, body, headers = self.conn.request.call_args.args
        self.assertEqual((method, body), ("GET", None))
        self.assertNotIn("Authorization", headers)
        sim.ENV.clear()
        self.api("/weather", {"preset": True})
        self.assertIn("latitude=66.5&longitude=25.73", self.conn.request.call_args.args[1])


if __name__ == "__main__":
    unittest.main()
