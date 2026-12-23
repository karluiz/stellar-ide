#!/usr/bin/env python3
"""Stellar's voice: speaks the sentences Stellar sends, one after the other, and stops at once when told.

Stellar starts it and writes one JSON object a line on its input:
  {"say": "A sentence.", "id": 7}      speak it after what is already waiting ("lang": "es" or "en" to force)
  {"stop": true}                        stop the voice now and forget what was waiting
  {"quit": true}                        leave
  {"listen": true, "barge": false, "silence": 0.6}
                                        open the microphone and hear: a turn ends after that much silence;
                                        barge: hear while the voice speaks too (headphones), so speaking stops it
  {"listen": false}                     close the microphone
                                        ("barge": "auto" decides it from where the sound goes: headphones or a headset, yes)
  {"chime": "ready"}                    a short sound: "ready" (two rising notes), "end" (two falling)
It answers one JSON object a line: {"ready": true, "on": "gpu"|"cpu"}, {"speaking": 7}, {"spoken": 7},
{"stopped": true}, {"error": "..."}; and for the ear: {"ears": true} once it can hear, {"voice": true} when
someone starts to speak, {"hearing": "words so far"}, {"voice": false} when they stop, then
{"heard": "what was said", "lang": "es"} ("" when nothing in it was speech).
The speech model is Kokoro; the sound goes out through pacat (PipeWire or PulseAudio), or afplay on macOS.
The ear is faster-whisper with its Silero voice detector, the microphone read through parec. Nothing is
sent anywhere: sound in, text out, text in, sound out, on this computer.
"""
import collections, json, os, queue, re, shutil, subprocess, sys, tempfile, threading, time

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


def headphones():
    """True when the sound goes to headphones or a headset: then the microphone does not hear the voice."""
    try:
        default = subprocess.run(["pactl", "get-default-sink"], capture_output=True, text=True, timeout=2).stdout.strip()
        listing = subprocess.run(["pactl", "list", "sinks"], capture_output=True, text=True, timeout=2, env={**os.environ, "LC_ALL": "C"}).stdout
    except Exception:
        return False
    for block in listing.split("Sink #"):
        if default and f"Name: {default}" in block:
            words = " ".join(line.strip().lower() for line in block.splitlines() if "form_factor" in line or "Active Port" in line)
            return any(kind in words for kind in ("headset", "headphone", "hands-free", "handsfree", "earbud"))
    return False


def chime(name, rate=24000):
    """Two soft notes: rising when the talk is ready, falling when it ends."""
    import numpy as np
    notes = (659.25, 880.0) if name == "ready" else (880.0, 587.33)
    parts = []
    for at, tone in enumerate(notes):
        t = np.arange(int(rate * (0.16 if at == 0 else 0.34))) / rate
        body = np.sin(2 * np.pi * tone * t) + 0.25 * np.sin(2 * np.pi * 2 * tone * t)
        shape = np.minimum(1.0, t / 0.008) * np.exp(-t * (9.0 if at == 0 else 7.0))
        parts.append(0.22 * body * shape)
    return np.concatenate(parts).astype("float32"), rate


class Voice:
    def __init__(self):
        self.waiting = queue.Queue()     # sentences to make into sound
        self.ready = queue.Queue()       # sound to play
        self.turn = 0                    # raised by stop: older sentences are dropped where they stand
        self.player = None
        self.making = False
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
            self.making = True
            try:
                voice, code = VOICES.get(lang or language(text), VOICES["en"])
                audio, rate = self.kokoro.create(text, voice=voice, speed=float(os.environ.get("STELLAR_LIVE_SPEED", "1.0")), lang=code)
                self.ready.put((turn, ident, audio, rate))
            except Exception as error:
                say({"error": str(error)[:200], "id": ident})
                say({"spoken": ident})
            self.making = False

    def play(self):
        while True:
            turn, ident, audio, rate = self.ready.get()
            if turn != self.turn and ident >= 0:
                continue
            if ident >= 0:   # (a chime is not a sentence: nobody is told)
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
            if turn == self.turn and ident >= 0:
                say({"spoken": ident})

    def busy(self):
        return not self.waiting.empty() or not self.ready.empty() or (self.player is not None and self.player.poll() is None) or self.making

    def stop(self):
        self.turn += 1
        with self.lock:
            if self.player and self.player.poll() is None:
                self.player.kill()
        say({"stopped": True})


RATE, FRAME = 16000, 512     # the detector hears 32 ms at a time


class Ear:
    """The microphone, open while Stellar listens: who speaks, when they stop, and what they said."""

    def __init__(self, voice):
        self.voice = voice
        self.on = False
        self.barge = False
        self.auto = False
        self.checked = 0.0
        self.silence = 0.6
        self.mic = None
        self.jobs = queue.Queue()
        self.model = None
        self.detector = None
        self.newest = 0
        threading.Thread(target=self.load, daemon=True).start()

    def load(self):
        try:
            import faster_whisper, numpy, onnxruntime
            self.np = numpy
            folder = os.path.join(os.path.dirname(faster_whisper.__file__), "assets")
            name = sorted(f for f in os.listdir(folder) if f.startswith("silero") and f.endswith(".onnx"))[-1]
            options = onnxruntime.SessionOptions()
            options.inter_op_num_threads = options.intra_op_num_threads = 1
            options.log_severity_level = 3
            self.detector = onnxruntime.InferenceSession(os.path.join(folder, name), sess_options=options, providers=["CPUExecutionProvider"])
            self.context = 576 - FRAME if self.detector.get_inputs()[0].shape[-1] == 576 else 0
            size = os.environ.get("STELLAR_LIVE_EAR", "large-v3-turbo" if self.voice.on == "gpu" else "small")
            try:
                if self.voice.on != "gpu":
                    raise RuntimeError("no GPU")
                self.model = faster_whisper.WhisperModel(size, device="cuda", compute_type="float16")
            except Exception:
                self.model = faster_whisper.WhisperModel(size if self.voice.on != "gpu" else "small", device="cpu", compute_type="int8")
            self.model.transcribe(numpy.zeros(RATE, dtype="float32"), beam_size=1)   # the first one is slow: paid here
            threading.Thread(target=self.hear, daemon=True).start()
            threading.Thread(target=self.write, daemon=True).start()
            say({"ears": True})
        except Exception as error:
            say({"ears": False, "error": str(error).splitlines()[0][:200] if str(error) else "the ear could not be loaded"})

    def listen(self, on, barge, silence):
        self.auto = barge == "auto"
        self.barge, self.silence = (headphones() if self.auto else bool(barge)), max(0.3, min(3.0, float(silence)))
        self.checked = time.time()
        self.on = bool(on)
        if not self.on and self.mic and self.mic.poll() is None:
            self.mic.kill()   # the microphone is closed, not only ignored

    def open(self):
        custom = os.environ.get("STELLAR_LIVE_MIC")   # a test's stand-in for the microphone: raw 16 kHz mono s16le on its output
        command = custom.split() if custom else ["parec", "--raw", "--format=s16le", f"--rate={RATE}", "--channels=1", "--latency-msec=30", "--client-name=Stellar"]
        return subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

    def chance(self, frame):
        """How likely this frame is speech (0 to 1)."""
        np = self.np
        sound = np.concatenate([self.tail, frame]) if self.context else frame
        self.tail = frame[-self.context:] if self.context else self.tail
        out = self.detector.run(None, {"input": sound[None, :].astype("float32"), "h": self.h, "c": self.c})
        self.h, self.c = out[1], out[2]
        return float(out[0].reshape(-1)[-1])

    def hear(self):
        np = self.np
        while True:
            if not self.on:
                time.sleep(0.05)
                continue
            try:
                self.mic = self.open()
            except Exception as error:
                say({"error": "no microphone: " + str(error)[:160]})
                self.on = False
                continue
            self.h = np.zeros((1, 1, 128), dtype="float32")
            self.c = np.zeros((1, 1, 128), dtype="float32")
            self.tail = np.zeros(self.context, dtype="float32")
            before = collections.deque(maxlen=12)   # what was heard just before the first word
            sound, speaking, run, quiet, loud, partial, hushed_until = [], False, 0, 0, 0, 0.0, 0.0
            while self.on:
                raw = self.mic.stdout.read(FRAME * 2)
                if len(raw) < FRAME * 2:
                    break
                frame = np.frombuffer(raw, dtype="<i2").astype("float32") / 32768.0
                likely = self.chance(frame) > 0.5
                # While its own voice sounds the ear is deaf, unless the person wears headphones (barge):
                # then a longer run of speech is asked for before it counts.
                talking = self.voice.busy()
                if self.auto and time.time() - self.checked > 5.0 and not speaking:
                    self.checked = time.time()   # (headphones can be put on or taken off during a talk)
                    threading.Thread(target=lambda: setattr(self, "barge", headphones()), daemon=True).start()
                if talking and not self.barge and not speaking:
                    hushed_until = time.time() + 0.3   # (and a moment after, for the room to go quiet)
                if time.time() < hushed_until and not speaking:
                    before.clear()
                    run = 0
                    continue
                if not speaking:
                    before.append(frame)
                    run = run + 1 if likely else 0
                    if run >= (10 if talking else 4):
                        speaking, sound, quiet, loud, partial = True, list(before), 0, run, time.time()
                        before.clear()
                        self.newest += 1
                        say({"voice": True})
                    continue
                sound.append(frame)
                quiet = 0 if likely else quiet + 1
                loud += 1 if likely else 0
                ended = quiet * FRAME / RATE >= self.silence or len(sound) * FRAME / RATE > 60
                if ended:
                    speaking, run = False, 0
                    say({"voice": False})
                    self.jobs.put((self.newest, True, np.concatenate(sound), loud * FRAME / RATE))
                    sound = []
                elif time.time() - partial > 0.8 and self.jobs.empty():
                    partial = time.time()
                    self.jobs.put((self.newest, False, np.concatenate(sound), loud * FRAME / RATE))
            if speaking:
                say({"voice": False})
                say({"heard": ""})
            if self.mic.poll() is None:
                self.mic.kill()
            if self.on and os.environ.get("STELLAR_LIVE_MIC"):
                self.on = False   # (a test's microphone ends with its file)

    def write(self):
        junk = ("amara.org", "thanks for watching", "gracias por ver", "subtítulos")
        while True:
            number, final, sound, spoken = self.jobs.get()
            if not final and (number != self.newest or not self.jobs.empty()):
                continue   # a newer piece is waiting: this one is old
            text, language = "", ""
            if spoken >= 0.25:
                try:
                    pieces, info = self.model.transcribe(sound, beam_size=1, condition_on_previous_text=False, vad_filter=False)
                    text = " ".join(piece.text.strip() for piece in pieces if piece.no_speech_prob < 0.6).strip()
                    language = info.language
                    if any(word in text.lower() for word in junk):
                        text = ""
                except Exception as error:
                    say({"error": str(error)[:200]})
            if final:
                say({"heard": text, "lang": language})
            elif text and number == self.newest:
                say({"hearing": text})


def main():
    try:
        voice = Voice()
    except Exception as error:
        say({"error": str(error)[:300], "fatal": True})
        return 1
    threading.Thread(target=voice.make, daemon=True).start()
    threading.Thread(target=voice.play, daemon=True).start()
    say({"ready": True, "on": voice.on})
    ear = Ear(voice)
    for line in sys.stdin:
        try:
            order = json.loads(line)
        except ValueError:
            continue
        if order.get("quit") and not order.get("chime"):
            break
        if order.get("chime"):
            try:
                audio, rate = chime(order["chime"])
                voice.ready.put((voice.turn, -1, audio, rate))
            except Exception:
                pass
            if order.get("quit"):   # the last sound of a talk: heard before leaving
                time.sleep(0.75)
                break
        elif "listen" in order:
            ear.listen(order["listen"], order.get("barge", False), order.get("silence", 0.6))
        elif order.get("stop"):
            voice.stop()
        elif order.get("say", "").strip():
            voice.waiting.put((voice.turn, order.get("id", 0), order["say"].strip(), order.get("lang")))
    voice.stop()
    return 0


if __name__ == "__main__":
    code = main()
    sys.stdout.flush()
    os._exit(code)   # the GPU library does not always leave cleanly with its threads still up
