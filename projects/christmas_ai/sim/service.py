"""Host adapter for the C theatre. Binds only to loopback, never serves the repo."""

import ctypes as c
import io
import json
import re
import wave
import http.client
import mimetypes
import argparse
import secrets
import subprocess
import sys
import tempfile
from threading import BoundedSemaphore
from functools import lru_cache
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
from local_env import read_env

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MEDIA = ROOT / "artifacts/media"
FIELDS = "scene fire lights brightness pattern music volume playing".split()
State = c.c_int * len(FIELDS)
core = c.CDLL(str(ROOT / "artifacts/theater.so"))
core.theater_apply.restype = c.c_bool
core.score_play.restype = core.cue_mix.restype = None
MOTIFS = "圣诞树 爱心 雪花 星星 礼盒 铃铛 雪人 袜子 猫 小熊 笑脸 驯鹿 姜饼人 拐杖糖 蜡烛 宝石 彩球 月亮 花环 松果 手套 茶杯 木屋 音符 雨伞 烟花 信封 蝴蝶结".split()
SONGS = "铃儿响叮当 祝你圣诞快乐 装饰大厅 平安夜".split()
SCENES = ("雪夜来访", "点亮木屋", "星火暖屋", "雪夜漫步", "星光焰火", "江南灯会")
STORIES = (
    "圣诞老人踩着新雪，正要敲门，门把上却挂着一只小小的毛线手套。"
    "他把手伸进去，摸到一张纸条，上面歪歪扭扭地写着，给最晚回家的人。"
    "他笑了，把手套套在冰凉的门环上。没过多久，小猫从门缝里探出头来，"
    "递给他另一只。原来，屋里一直有人在等他。",
    "小猫踮起脚，想把树顶那颗星星点亮，可它越着急，星星就越暗。"
    "圣诞老人请它闭上眼睛，听听屋里有什么声音。木柴噼啪，茶壶咕嘟，"
    "还有窗台上一只冻得打哆嗦的小鸟。小猫赶紧开窗，让小鸟坐在炉边。"
    "等它回过头，树顶的星星已经亮得像一颗小太阳了。",
    "壁炉边的小猫收到了一封没有地址的信。信上只有一枚湿漉漉的爪印。"
    "它顺着窗外的脚印一路找去，在松树下遇见一只迷路的小狐狸。"
    "小猫把红围巾的一头递给它，牵着它走回木屋。两只小家伙挨着炉火睡着了。"
    "天亮时，窗台上多了一封回信，这次有两枚爪印。",
    "雪人有了帽子，有了围巾，却还是皱着眉头。圣诞老人问他少了什么。"
    "雪人指着远处的广场，说自己从来没有看过烟花。老人推来一辆小雪橇，"
    "把雪人稳稳地扶了上去。第一朵烟花在头顶绽开时，雪人笑了，"
    "两颗煤球眼睛里，各自盛着一片五彩斑斓的夜空。",
    "最后一朵烟花落下时，一粒金色的火星掉进雪人的帽子里。"
    "雪人把它捧在掌心，听见一个小小的声音说，带我回河边吧。"
    "他和圣诞老人乘上雪橇，顺着月光飞到了江南。石桥下，一盏小鱼灯正在等它。"
    "火星轻轻一跳，鱼灯亮了，整条河都跟着摇起了金色的尾巴。",
    "石桥上，一个孩子举着鱼灯，低头找河里的月亮。水面都是灯影，怎么也找不到。"
    "他轻轻吹灭了自己的灯，岸边的人们也跟着把灯藏到身后。"
    "河心慢慢浮出一轮圆月，还映着一架掠过月亮的雪橇。孩子笑着举起鱼灯，"
    "一盏又一盏暖光陪着月亮，一直游到桥的那一边。",
)
RULE = (
    "你是木屋里的圣诞老人，用中文温暖而简短地回应。不编造实时信息。"
    "只返回一个JSON对象，三个字段：text 中文短句，action 英文动作，value 整数。"
    "只按用户明确要求操作。普通聊天 noop、回屋 home、出门 outside、看烟花 fireworks、去江南灯会 jiangnan、重播 replay 均为 value=0。"
    '例：我想看烟花 → {"text":"抬头看，烟花开了！","action":"fireworks","value":0}。'
    "壁炉 fire 或房间灯 lights 值 0关1开，亮度 brightness 值15到100，音量 volume 值0到100，"
    f"点阵绘图 pattern 值从0开始按顺序对应{'、'.join(MOTIFS)}，音乐 music 从0开始按顺序对应{'、'.join(SONGS)}。"
)

try:
    ENV = read_env(ROOT / ".env", prefixes=("GLM_", "AI_LIVE", "WEATHER_"))
except (ValueError, OSError):
    print("本地配置无法解析，已切换至离线演示。", file=sys.stderr)
    ENV = {}
LIVE = ENV.get("AI_LIVE") == "1" and bool(ENV.get("GLM_API_KEY"))


def move(payload):
    st = State()
    core.theater_init(st)
    if payload.get("state"):
        for i, k in enumerate(FIELDS):
            v = payload["state"][k]
            if (
                type(v) is not int
                or not 0 <= v <= 100
                or not core.theater_apply(st, b"play" if k == "playing" else k.encode(), v)
            ):
                raise ValueError("state")
    action = payload.get("action", "noop")
    value = payload.get("value", 0)
    if not isinstance(action, str) or not re.fullmatch("[a-z]+", action):
        raise ValueError("input")
    if type(value) is not int or not (0 <= value <= 100 or (action == "swipe" and value == -1)):
        raise ValueError("input")
    if not core.theater_apply(st, action.encode(), value):
        raise ValueError("command")
    return dict(zip(FIELDS, st))


@lru_cache(maxsize=8)
def sound(n, *, cue=False):
    length, render = ((core.cue_length, core.cue_mix) if cue
                      else (core.score_length, core.score_play))
    samples = length(n)
    pcm = (c.c_int16 * samples)()
    render(n, 0, pcm, samples)
    f = io.BytesIO()
    with wave.open(f, "wb") as out:
        out.setparams((1, 2, 24000, samples, "NONE", ""))
        out.writeframes(bytes(pcm))
    return f.getvalue()


def patterns():
    rows = (c.c_uint16 * 16)()
    result = []
    for i in range(28):
        frames = []
        for j in range(11):
            core.theater_matrix(i, j, rows)
            frames.append(list(rows))
        result.append(frames)
    return result


class RemoteError(ValueError):
    def __init__(self, status, data):
        super().__init__("service unavailable")
        self.status = status
        self.code = None
        try:
            code = str(json.loads(data)["error"]["code"])
            if re.fullmatch(r"[0-9]{3,6}", code):
                self.code = code
        except (KeyError, TypeError, ValueError):
            pass


def request(host, path, body=None, mime="application/json"):
    headers = {}
    if body is not None:
        if host != "open.bigmodel.cn" or not LIVE:
            raise ValueError("disabled")
        headers = {"Authorization": "Bearer " + ENV["GLM_API_KEY"], "Content-Type": mime}
    conn = http.client.HTTPSConnection(host, timeout=45)
    try:
        conn.request("GET" if body is None else "POST", path, body, headers)
        response = conn.getresponse()
        data = response.read(4000001)
        if response.status != 200 or len(data) > 4000000:
            raise RemoteError(response.status, data)
        return data
    finally:
        conn.close()


def glm(endpoint, data, mime="application/json"):
    if isinstance(data, dict):
        data = json.dumps(data, ensure_ascii=False).encode()
    return request("open.bigmodel.cn", "/api/paas/v4/" + endpoint, data, mime)


def tts(text):
    if not isinstance(text, str) or not text.strip():
        raise ValueError("text")
    wav = glm(
        "audio/speech",
        dict(
            model=ENV.get("GLM_TTS_MODEL", "glm-tts"),
            input=text[:220],
            voice=ENV.get("GLM_TTS_VOICE") or "xiaochen",
            stream=False,
            response_format="wav",
        ),
    )
    if not wav.startswith(b"RIFF"):
        raise ValueError("audio")
    return wav


def asr(wav):
    with wave.open(io.BytesIO(wav)) as r:
        n = r.getnframes()
        if (
            (r.getframerate(), r.getnchannels(), r.getsampwidth()) != (16000, 1, 2)
            or not 0 < n <= 240000
            or len(r.readframes(n)) != n * 2
        ):
            raise ValueError("wav")
    boundary = secrets.token_hex(16)
    model = ENV.get("GLM_ASR_MODEL", "glm-asr-2512")
    data = (
        (
            f'--{boundary}\r\nContent-Disposition: form-data; name="model"\r\n\r\n{model}\r\n'
            f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="voice.wav"\r\n'
            "Content-Type: audio/wav\r\n\r\n"
        ).encode()
        + wav
        + f"\r\n--{boundary}--\r\n".encode()
    )
    return json.loads(glm("audio/transcriptions", data, "multipart/form-data; boundary=" + boundary))[
        "text"
    ]


def local(text, scene=2):
    if "故事" in text:
        return "noop", 0, STORIES[scene]
    off = any(word in text for word in ["关", "熄", "灭"])
    if "点阵" in text or "画" in text:
        for i, name in enumerate(MOTIFS):
            if name in text:
                return "pattern", i, "把" + name + "画在壁炉上方了。"
    number = re.search(r"\d{1,3}", text)
    if "亮度" in text or "暗一点" in text:
        return (
            "brightness",
            max(15, min(100, int(number[0]) if number else 40)),
            "把光调柔一点，留给雪花。",
        )
    if "灯会" in text or "江南" in text:
        return "jiangnan", 0, "穿过雪夜，一起去江南看河灯吧。"
    if "烟花" in text and "点阵" not in text:
        return "fireworks", 0, "抬头，第一朵烟花送给你。"
    if "雪人" in text and "点阵" not in text:
        return "outside", 0, "把围巾戴好，去雪地里走走吧。"
    if "火" in text or "壁炉" in text:
        return "fire", int(not off), "炉火熄了，余温还在。" if off else "炉火正暖，来烤烤手。"
    if "灯" in text:
        return "lights", int(not off), "晚安，好梦。" if off else "一屋子的星星都亮了。"
    if "回" in text or "屋" in text:
        return "home", 0, "欢迎回到木屋。"
    for i, name in enumerate(MOTIFS):
        if name in text:
            return "pattern", i, "把" + name + "画在壁炉上方了。"
    if "音乐" in text or "歌" in text or "八音盒" in text or any(s in text for s in SONGS):
        if off or "暂停" in text:
            return "play", 0, "八音盒歇一会儿。"
        index = next((i for i, s in enumerate(SONGS) if s in text), 0)
        return "music", index, "听一曲《" + SONGS[index] + "》吧。"
    return "noop", 0, "愿每一扇等你回家的窗，都亮着暖光。圣诞快乐！"


# Only the built-in offline script can reach the local speech engine. In
# particular, never pass arbitrary input, transcripts or GLM text to say.
PREVIEW_LINES = {
    local(prompt)[2] for prompt in (
        "亮度", "灯会", "烟花", "雪人", "火", "关火", "灯", "关灯", "回", "关音乐", "故事", "祝福",
        *SONGS, *("画" + name for name in MOTIFS),
    )
} | {"宫灯上亮起了" + name + "。" for name in MOTIFS} | set(STORIES)
PREVIEW_SLOT = BoundedSemaphore(1)


@lru_cache(maxsize=6)
def preview(text):
    if sys.platform != "darwin" or text not in PREVIEW_LINES or not PREVIEW_SLOT.acquire(timeout=1):
        raise ValueError("local preview unavailable")
    try:
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "line.wav"
            subprocess.run(
                ["/usr/bin/say", "-v", "Grandpa (中文（中国大陆）)", "-r", "155",
                 "-o", str(out), "--data-format=LEI16@22050", text],
                stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                check=True, timeout=12,
            )
            data = out.read_bytes()
            with wave.open(io.BytesIO(data)) as w:
                if not w.getnframes() or w.getnchannels() != 1 or w.getsampwidth() != 2:
                    raise ValueError("invalid preview")
            return data
    finally:
        PREVIEW_SLOT.release()


def ask(payload):
    live = payload.get("live") is True and LIVE
    text = payload["text"].strip()[:320]
    if not text:
        raise ValueError("empty")
    scene = payload.get("scene", 2)
    if type(scene) is not int or not 0 <= scene < len(SCENES):
        raise ValueError("scene")
    story = "故事" in text
    if live:
        deep = payload.get("deep") is True
        rule = RULE
        if story:
            rule = (
                f"你是圣诞老人，请围绕眼前的「{SCENES[scene]}」讲一个110至145字的中文故事。"
                "写出开头、转折和温暖的结尾，适合朗读，不使用标题、表情或舞台提示，禁止操作设备。"
                '只返回一个JSON对象，格式为 {"text":"故事全文","action":"noop","value":0}。'
            )
        params = {
            "model": ENV.get("GLM_REASONING_MODEL", "glm-5.3-flash")
            if deep
            else ENV.get("GLM_CHAT_MODEL", "glm-4-flash-250414"),
            "messages": [{"role": "system", "content": rule}, {"role": "user", "content": text}],
            "max_tokens": 1200 if deep else 384,
            "response_format": {"type": "json_object"},
        }
        if not deep and params["model"] != "glm-4-flash-250414":
            params["thinking"] = {"type": "disabled"}
        choice = json.loads(glm("chat/completions", params))["choices"][0]
        if choice.get("finish_reason", "stop") != "stop":
            raise ValueError("unfinished")
        reply = json.loads(choice["message"]["content"])
        if not isinstance(reply, dict) or set(reply) != {"action", "value", "text"}:
            raise ValueError("bad reply")
        action, value, words = reply["action"], reply["value"], reply["text"]
        if (
            action
            not in "fire lights brightness pattern music volume outside home replay fireworks jiangnan noop".split()
        ):
            raise ValueError("bad action")
    else:
        action, value, words = local(text, scene)
    move(dict(action=action, value=value))
    if not isinstance(words, str) or not words.strip() or "\x00" in words:
        raise ValueError("bad text")
    if story:
        # No model-generated action is allowed to change the scene during a story.
        if len(words) > 220:
            raise ValueError("story too long")
        action, value = "noop", 0
    return dict(action=action, value=value, text=words[:220], live=live)


def weather(preset=False):
    lat, lon = (66.5, 25.73) if preset else (float(ENV["WEATHER_LAT"]), float(ENV["WEATHER_LON"]))
    if not -90 <= lat <= 90 or not -180 <= lon <= 180:
        raise ValueError("coordinates")
    path = (
        f"/v1/forecast?latitude={lat}&longitude={lon}&current=temperature_2m,weather_code&timezone=auto"
    )
    d = json.loads(request("api.open-meteo.com", path))["current"]
    return {"temp": d["temperature_2m"], "code": d["weather_code"]}


class Host(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def allowed(self):
        return self.headers.get("Host") == f"127.0.0.1:{self.server.server_port}"

    def data(self, body, mime="application/json", status=200):
        if mime == "application/json":
            body = json.dumps(body, ensure_ascii=False).encode()
        headers = {}
        r = self.headers.get("Range", "")
        if mime in ("audio/wav", "video/mp4") and (m := re.fullmatch(r"bytes=(\d+)-(\d*)", r)):
            a, b = int(m[1]), min(int(m[2] or len(body) - 1), len(body) - 1)
            if a > b:
                return self.send_error(416)
            headers["Content-Range"] = f"bytes {a}-{b}/{len(body)}"
            body = body[a : b + 1]
            status = 206
        self.send_response(status)
        self.send_header("Content-Type", mime)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Cross-Origin-Resource-Policy", "same-origin")
        self.send_header("Permissions-Policy", "camera=(), microphone=(self)")
        self.send_header(
            "Content-Security-Policy",
            "default-src 'self'; style-src 'self' 'unsafe-inline'; media-src 'self' blob:; frame-ancestors 'none'",
        )
        self.send_header("Accept-Ranges", "bytes")
        for k, v in headers.items():
            self.send_header(k, v)
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_GET(self):
        if not self.allowed():
            return self.send_error(403)
        p = self.path.split("?")[0]
        if p == "/boot":
            return self.data(
                dict(
                    state=move({}),
                    live=LIVE,
                    weather=bool(ENV.get("WEATHER_LAT") and ENV.get("WEATHER_LON")),
                    matrix=patterns(),
                    names=MOTIFS,
                    songs=SONGS,
                    cues=[[core.scene_cue(a, b) for b in range(6)] for a in range(6)],
                    opening=[core.opening_cue(scene) for scene in range(len(SCENES))],
                )
            )
        if re.fullmatch(r"/[0-3]\.wav", p):
            return self.data(sound(int(p[1])), "audio/wav")
        if m := re.fullmatch(r"/cue-([1-4])\.wav", p):
            return self.data(sound(int(m[1]), cue=True), "audio/wav")
        if p in ("/", "/app.js", "/style.css", "/calendar.js"):
            f = HERE / ("index.html" if p == "/" else p[1:])
        elif p == "/ms-ui.js":
            f = ROOT / "sdk/ms_ui/theme.js"
        elif p in ("/cold.jpg", "/dim.mp4") or re.fullmatch(r"/([0-5]\.(jpg|mp4)|start([0-5]|dim)\.jpg)", p):
            f = MEDIA / p[1:]
        elif p == "/bauble.png":
            f = HERE.parent / "art/bauble.png"
        else:
            return self.send_error(404)
        if not f.is_file():
            return self.send_error(404)
        self.data(f.read_bytes(), mimetypes.guess_type(f.name)[0])

    def do_POST(self):
        if (
            not self.allowed()
            or self.headers.get("Origin") != "http://" + self.headers["Host"]
            or self.headers.get("X-Theatre") != "1"
        ):
            return self.send_error(403)
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not 0 < size <= 500000:
                return self.send_error(413)
            raw = self.rfile.read(size)
            if self.path == "/asr":
                return self.data({"text": asr(raw)})
            payload = json.loads(raw)
            if self.path == "/action":
                return self.data(move(payload))
            if self.path == "/ask":
                return self.data(ask(payload))
            if self.path == "/tts":
                return self.data(tts(payload["text"]), "audio/wav")
            if self.path == "/preview":
                return self.data(preview(payload["text"]), "audio/wav")
            if self.path == "/weather":
                return self.data(weather(payload.get("preset") is True))
            self.send_error(404)
        except RemoteError as e:
            self.data({"error": "远程服务暂不可用", "status": e.status, "code": e.code}, status=502)
        except Exception:
            self.data({"error": "请求未完成，请检查设置或网络。"}, status=400)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8731)
    server = ThreadingHTTPServer(("127.0.0.1", ap.parse_args().port), Host)
    print(f"http://127.0.0.1:{server.server_port}/", flush=True)
    server.serve_forever()
