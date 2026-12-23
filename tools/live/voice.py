#!/usr/bin/env python3
"""Stellar's voice: speaks the sentences Stellar sends, one after the other, and stops at once when told.

Stellar starts it and writes one JSON object a line on its input:
  {"say": "A sentence.", "id": 7}      speak it after what is already waiting ("lang": "es" or "en" to force)
  {"stop": true}                        stop the voice now and forget what was waiting
  {"quit": true}                        leave
It answers one JSON object a line: {"ready": true, "on": "gpu"|"cpu"}, {"speaking": 7}, {"spoken": 7},
{"stopped": true}, {"error": "..."}. The speech model is Kokoro; the sound goes out through pacat (PipeWire
or PulseAudio), or afplay on macOS. Nothing is sent anywhere: text in, sound out, on this computer.
"""
import json, os, queue, re, shutil, subprocess, sys, tempfile, threading

HERE = os.path.dirname(os.path.abspath(__file__))
MODELS = os.environ.get("STELLAR_LIVE_MODELS", os.path.join(HERE, "models"))
VOICES = {"en": ("af_heart", "en-us"), "es": ("ef_dora", "es")}
SPANISH = re.compile(r"[áéíóúñ¿¡]|\b(el|la|los|las|que|de|en|un|una|es|está|para|con|por|no|sí|pero|como|ya|hay|lo|se|su|al|del)\b", re.I)


def say(event):
    sys.stdout.write(json.dumps(event) + "\n")
    sys.stdout.flush()


def language(text):
    words = max(1, len(text.split()))
    return "es" if len(SPANISH.findall(text)) / words > 0.18 else "en"


class Voice:
    def __init__(self):
        self.waiting = queue.Queue()     # sentences to make into sound
        self.ready = queue.Queue()       # sound to play
        self.turn = 0                    # raised by stop: older sentences are dropped where they stand
        self.player = None
        self.lock = threading.Lock()
        want = os.environ.get("STELLAR_LIVE_DEVICE", "gpu")
        self.kokoro, self.on = None, "cpu"
        for provider, name in ((("CUDAExecutionProvider", "gpu"),) if want == "gpu" else ()) + (("CPUExecutionProvider", "cpu"),):
            try:
                os.environ["ONNX_PROVIDER"] = provider
                from kokoro_onnx import Kokoro
                kokoro = Kokoro(os.path.join(MODELS, "kokoro-v1.0.onnx"), os.path.join(MODELS, "voices-v1.0.bin"))
                kokoro.create("Hola.", voice="ef_dora", lang="es")   # the first one is slow: paid here, not in the talk
                self.kokoro, self.on = kokoro, name
                break
            except Exception as error:   # no GPU library here: the CPU speaks, slower
                self.problem = str(error).splitlines()[0][:200]
        if not self.kokoro:
            raise RuntimeError(getattr(self, "problem", "the speech model could not be loaded"))

    def make(self):
        while True:
            turn, ident, text, lang = self.waiting.get()
            if turn != self.turn:
                continue
            try:
                voice, code = VOICES.get(lang or language(text), VOICES["en"])
                audio, rate = self.kokoro.create(text, voice=voice, speed=float(os.environ.get("STELLAR_LIVE_SPEED", "1.0")), lang=code)
                self.ready.put((turn, ident, audio, rate))
            except Exception as error:
                say({"error": str(error)[:200], "id": ident})
                say({"spoken": ident})

    def play(self):
        while True:
            turn, ident, audio, rate = self.ready.get()
            if turn != self.turn:
                continue
            say({"speaking": ident})
            try:
                custom = os.environ.get("STELLAR_LIVE_PLAYER")   # a test's stand-in for the speaker: raw sound on its input
                if custom or shutil.which("pacat"):
                    command = custom.split() if custom else ["pacat", "--raw", "--format=float32le", f"--rate={rate}", "--channels=1", "--latency-msec=40", "--client-name=Stellar"]
                    with self.lock:
                        self.player = subprocess.Popen(command, stdin=subprocess.PIPE, stderr=subprocess.DEVNULL)
                    try:
                        self.player.stdin.write(audio.astype("float32").tobytes())
                        self.player.stdin.close()
                    except BrokenPipeError:
                        pass
                    self.player.wait()
                else:   # macOS: a file and afplay
                    import soundfile
                    with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as file:
                        soundfile.write(file.name, audio, rate)
                    with self.lock:
                        self.player = subprocess.Popen(["afplay", file.name])
                    self.player.wait()
                    os.unlink(file.name)
            except Exception as error:
                say({"error": str(error)[:200], "id": ident})
            if turn == self.turn:
                say({"spoken": ident})

    def stop(self):
        self.turn += 1
        with self.lock:
            if self.player and self.player.poll() is None:
                self.player.kill()
        say({"stopped": True})


def main():
    try:
        voice = Voice()
    except Exception as error:
        say({"error": str(error)[:300], "fatal": True})
        return 1
    threading.Thread(target=voice.make, daemon=True).start()
    threading.Thread(target=voice.play, daemon=True).start()
    say({"ready": True, "on": voice.on})
    for line in sys.stdin:
        try:
            order = json.loads(line)
        except ValueError:
            continue
        if order.get("quit"):
            break
        if order.get("stop"):
            voice.stop()
        elif order.get("say", "").strip():
            voice.waiting.put((voice.turn, order.get("id", 0), order["say"].strip(), order.get("lang")))
    voice.stop()
    return 0


if __name__ == "__main__":
    code = main()
    sys.stdout.flush()
    os._exit(code)   # the GPU library does not always leave cleanly with its threads still up
