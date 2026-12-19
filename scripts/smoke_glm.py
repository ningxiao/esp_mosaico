"""Explicit opt-in, one synthetic voice turn. No live microphone, logs or files."""

import argparse
import io
from pathlib import Path
import subprocess
import sys
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "projects/christmas_ai/sim"))
import service


def resample(wav):
    pcm = subprocess.run(
        [
            "ffmpeg",
            "-nostdin",
            "-v",
            "error",
            "-f",
            "wav",
            "-i",
            "pipe:0",
            "-ac",
            "1",
            "-ar",
            "16000",
            "-f",
            "s16le",
            "pipe:1",
        ],
        input=wav,
        check=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
    ).stdout
    buf = io.BytesIO()
    with wave.open(buf, "wb") as out:
        out.setparams((1, 2, 16000, 0, "NONE", ""))
        out.writeframes(pcm)
    return buf.getvalue(), len(pcm) / 32000


def run():
    parser = argparse.ArgumentParser()
    parser.add_argument("--live", action="store_true", required=True, help="调用真实智谱 API，可能计费")
    parser.add_argument("--text-only", action="store_true", help="只重试文本场景，跳过语音调用")
    args = parser.parse_args()
    if not service.LIVE:
        raise SystemExit("需要本地 GLM_API_KEY 和 AI_LIVE=1。")
    phrase = "我想看烟花。"
    errors = []

    def check(stage, call):
        try:
            result = call()
            print(stage, "OK", flush=True)
            return result
        except service.RemoteError as e:
            print(stage, "HTTP", e.status, "code", e.code, flush=True)
        except ValueError as e:
            label = (
                str(e)
                if str(e)
                in {"bad reply", "bad action", "command", "input", "unfinished", "audio", "bad text"}
                else "invalid format"
            )
            print(stage, label, flush=True)
        except Exception as e:
            print(stage, type(e).__name__, flush=True)
        errors.append(stage)

    result = None if args.text_only else check("TTS", lambda: resample(service.tts(phrase)))
    text = None
    if result:
        audio, duration = result
        print("合成音频 %.2f s" % duration)
        text = check("ASR", lambda: service.asr(audio))
        if not isinstance(text, str) or "烟花" not in text:
            errors.append("语义识别")
            text = None
    answer = check("GLM", lambda: service.ask(dict(live=True, text=text or phrase)))
    if answer and answer["live"] and service.move(answer)["scene"] == 4:
        print("本地 C 状态机 → 星光焰火")
    else:
        errors.append("场景控制")
    if errors:
        raise SystemExit("未通过 " + "、".join(errors))


if __name__ == "__main__":
    run()
