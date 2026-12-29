#!/usr/bin/env python3
"""Stellar's voice: speaks the sentences Stellar sends, one after the other, and stops at once when told.

Stellar starts it and writes one JSON object a line on its input:
  {"say": "A sentence.", "id": 7}      speak it after what is already waiting ("lang": "es" or "en" to force)
  {"stop": true}                        stop the voice now and forget what was waiting
  {"quit": true}                        leave
  {"unmute": true}                       take the system's own mute off the microphone (it says {"mic": "muted"} / {"mic": "open"})
  {"listen": true, "barge": false, "silence": 0.6}
                                        open the microphone and hear: a turn ends after that much silence;
                                        barge: hear while the voice speaks too (headphones), so speaking stops it
  {"listen": false}                     close the microphone
                                        ("barge": "auto" decides it from where the sound goes: headphones or a headset, yes)
                                        (on speakers "auto" hears through an echo canceller when PipeWire has one, so
                                        speaking stops the voice there too; without one the ear waits while the voice speaks)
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


class Echo:
    """On speakers the microphone hears the voice. PipeWire's echo canceller gives an output of its own, OUT,
    and a microphone of its own, CLEAN: what is played into OUT goes to the speakers and is taken out of
    what CLEAN hears, so the ear can listen while the voice speaks. Only the voice goes through it: measured
    here, that leaves almost nothing of the voice, while cancelling everything the speakers play (the
    canceller's monitor mode) left enough for the detector to take it for a person. It lives in a pw-cli
    this program starts and ends; when PipeWire or the canceller is not there, start() says no and
    nothing changes."""
    CLEAN, OUT = "stellar_live_mic", "stellar_live_out"

    def __init__(self):
        self.holder = None

    @staticmethod
    def there():
        try:
            listing = subprocess.run(["pactl", "list", "short", "sources"], capture_output=True, text=True, timeout=2).stdout
        except Exception:
            return False
        return any(line.split("\t")[1:2] == [Echo.CLEAN] for line in listing.splitlines())

    def start(self):
        if self.there():
            return True   # (another talk's, or one left behind: it is used as it is)
        if not shutil.which("pw-cli") or not shutil.which("pactl"):
            return False
        def with_parent():   # it ends with this program, however this program ends
            try:
                import ctypes, signal
                ctypes.CDLL("libc.so.6").prctl(1, signal.SIGTERM)
            except Exception:
                pass
        # (its automatic gain is off: it raised what was left of the voice towards the level of a person)
        settings = ('{ library.name = aec/libspa-aec-webrtc aec.args = { webrtc.gain_control = false } '
                    'source.props = { node.name = %s node.description = "Stellar Live microphone" } '
                    'sink.props = { node.name = %s node.description = "Stellar Live voice" } }' % (self.CLEAN, self.OUT))
        try:
            self.holder = subprocess.Popen(["pw-cli", "-m", "load-module", "libpipewire-module-echo-cancel", settings],
                                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, preexec_fn=with_parent)
        except Exception:
            return False
        for _ in range(30):
            time.sleep(0.1)
            if self.holder.poll() is not None:
                break
            if self.there():
                return True
        self.stop()
        return False

    def stop(self):
        if self.holder and self.holder.poll() is None:
            self.holder.terminate()
            try:
                self.holder.wait(timeout=1)
            except Exception:
                self.holder.kill()
        self.holder = None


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
        self.through = None              # the echo canceller's output, while the ear hears through it (Ear.route)
        self.ended = 0.0                 # when the last sound stopped
        self.texts = {}                  # the words of the sentences made into sound, by their number
        self.said = collections.deque(maxlen=2)   # the sentence being said and the one before it
        self.lang = ""                   # the language of the sentence being said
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
                self.texts[ident] = (text, "es" if code.startswith("es") else "en" if code.startswith("en") else "")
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
                words, self.lang = self.texts.pop(ident, ("", ""))
                self.said.append(words)
                say({"speaking": ident})
            try:
                custom = os.environ.get("STELLAR_LIVE_PLAYER")   # a test's stand-in for the speaker: raw sound on its input
                if custom or shutil.which("pacat"):
                    command = custom.split() if custom else ["pacat", "--raw", "--format=float32le", f"--rate={rate}", "--channels=1", "--latency-msec=40", "--client-name=Stellar"]
                    if not custom and self.through and Echo.there():
                        command.append("--device=" + self.through)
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
            self.ended = time.time()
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


TONGUES = ("en", "es")

# What the recogniser writes when it hears nothing it knows: the closing lines of the videos it learnt from.
PHANTOMS = (
    "amara.org", "thanks for watching", "thank you for watching", "gracias por ver", "subtítulos", "subtitulos",
    "subtitles by", "suscríbete", "suscribete", "subscribe to", "like and subscribe", "nos vemos en el próximo",
    "see you in the next", "transcribed by", "www.", "¡gracias!", "♪", "copyright", "all rights reserved",
    "broadcasting corporation", "todos los derechos",
)
ALONE = ("thank you", "thanks", "gracias", "you", "bye", "adiós", "adios", "okay", "so", "y", "the", "music", "música", "musica", "applause", "aplausos")


def sound_words(piece):
    """Whether a piece is words that were said: not silence taken for speech, not a guess, not a loop."""
    if piece.no_speech_prob >= 0.6 and piece.avg_logprob < -0.5:
        return False
    return piece.avg_logprob >= -1.0 and piece.compression_ratio <= 2.4


def phantom(text, seconds):
    """Whether a text is one of the recogniser's own inventions and not what the person said."""
    low = text.lower().strip()
    if not low:
        return False
    if any(one in low for one in PHANTOMS):
        return True
    bare = low.strip(" .,!?¡¿…[]()*")
    if bare in ALONE and seconds > 2.5:
        return True   # one stock word out of seconds of sound: noise, not an answer
    words = bare.split()
    if len(words) >= 6 and len(set(words)) <= len(words) // 3:
        return True   # the same few words again and again
    return len(words) / max(seconds, 0.1) > 9.0   # more words than a mouth says in that time

def plain_words(text):
    """The words of a text to compare by: lower case, no accents or marks, none of one or two letters."""
    import unicodedata
    bare = "".join(c for c in unicodedata.normalize("NFD", text.lower()) if unicodedata.category(c) != "Mn")
    return [word for word in re.findall(r"[a-zñ0-9]+", bare) if len(word) > 2]


STOPS = {"basta", "stop", "espera", "esperate", "detente", "silencio", "callate", "suficiente", "enough", "wait", "quiet", "hold", "shut"}


def someone_else(heard, said):
    """Whether words heard while the voice speaks are a person's and not the voice's own, come back through
    the microphone: half of them or more are not in what the voice is saying (a word heard a little wrong is still
    the voice's), or one of them asks it to stop."""
    import difflib
    words, own = plain_words(heard), set(plain_words(said))
    if not words:
        return False
    if any(word in STOPS and word not in own for word in words):
        return True
    new = [word for word in words if word not in own and not difflib.get_close_matches(word, own, n=1, cutoff=0.7)]
    return len(new) * 2 >= len(words)   # (half: "está bien" over a voice that just said "esta" is still a person)


class Ear:
    """The microphone, open while Stellar listens: who speaks, when they stop, and what they said."""

    def __init__(self, voice):
        self.voice = voice
        self.on = False
        self.barge = False
        self.auto = False
        self.echo = Echo()
        self.clean = False      # the microphone is the echo canceller's: on speakers, and it can hear over the voice
        self.verdicts = {}      # a sound over the voice, by its number: True a person's, False the voice's own
        self.checked = 0.0
        self.silence = 0.6
        self.mic = None
        self.jobs = queue.Queue()
        self.model = None
        self.detector = None
        self.newest = 0
        threading.Thread(target=self.load, daemon=True).start()
        threading.Thread(target=self.watch, daemon=True).start()

    @staticmethod
    def muted():
        """True when the system's own switch has the microphone off: then nothing reaches the ear."""
        try:
            return "yes" in subprocess.run(["pactl", "get-source-mute", "@DEFAULT_SOURCE@"], capture_output=True, text=True, timeout=2,
                                           env={**os.environ, "LC_ALL": "C"}).stdout.lower()
        except Exception:
            return False

    def watch(self):
        """Says when the system has the microphone muted, and when it no longer has: a talk that hears
        nothing must say why."""
        told = False
        while True:
            time.sleep(1.0)
            if not self.on or os.environ.get("STELLAR_LIVE_MIC"):
                continue
            now = self.muted()
            if now != told:
                told = now
                say({"mic": "muted" if now else "open"})

    def unmute(self):
        try:
            subprocess.run(["pactl", "set-source-mute", "@DEFAULT_SOURCE@", "0"], timeout=2)
        except Exception:
            pass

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

    def expect(self, words):
        """The names of this talk, "Raven, AccessRule": the recogniser leans towards them."""
        self.words = " ".join(str(words).split())[:600]

    def listen(self, on, barge, silence):
        self.auto = barge == "auto"
        self.silence = max(0.3, min(3.0, float(silence)))
        if self.auto:
            if on:
                self.route()
        else:
            self.barge = bool(barge)
        self.checked = time.time()
        self.on = bool(on)
        if not self.on and self.mic and self.mic.poll() is None:
            self.mic.kill()   # the microphone is closed, not only ignored

    def route(self):
        """Where the sound goes decides how the ear hears: with headphones the plain microphone, which does
        not hear the voice; on speakers the echo canceller's, when there is one. Either way speaking over
        the voice stops it; on speakers with no canceller the ear waits while the voice speaks."""
        phones = headphones()
        want = not phones and not os.environ.get("STELLAR_LIVE_MIC") and os.environ.get("STELLAR_LIVE_ECHO", "1") != "0"
        clean = self.echo.start() if want else False
        if not want:
            self.echo.stop()
        changed = clean != self.clean
        self.clean = clean
        self.voice.through = Echo.OUT if clean else None
        self.barge = phones or clean
        if changed and self.mic and self.mic.poll() is None:
            self.mic.kill()   # (the loop opens the other microphone)

    def whose(self, number, sound):
        """Reads a sound heard over the voice and says whose words they are (self.verdicts)."""
        person, began = False, time.time()
        try:
            pieces, _ = self.model.transcribe(sound, beam_size=1, without_timestamps=True, condition_on_previous_text=False,
                                              vad_filter=False, language=self.voice.lang or getattr(self, "tongue", None))
            pieces = list(pieces)
            text = " ".join(piece.text.strip() for piece in pieces if sound_words(piece)).strip()
            person = bool(text) and not phantom(text, len(sound) / RATE) and someone_else(text, " ".join(self.voice.said))
            # One word alone, read without much certainty, is what a scrap of the voice's own sound gives.
            kept = [piece for piece in pieces if sound_words(piece)]
            words = plain_words(text)
            if person and len(words) < 2 and not any(word in STOPS for word in words) and min(piece.avg_logprob for piece in kept) < -0.45:
                person = False
            if os.environ.get("STELLAR_LIVE_DEBUG"):
                say({"debug": "over the voice", "read": text, "person": person, "seconds": round(len(sound) / RATE, 2), "took": round(time.time() - began, 2)})
        except Exception as error:
            if os.environ.get("STELLAR_LIVE_DEBUG"):
                say({"debug": "over the voice", "error": str(error)[:200]})
        self.verdicts[number] = person

    def open(self):
        custom = os.environ.get("STELLAR_LIVE_MIC")   # a test's stand-in for the microphone: raw 16 kHz mono s16le on its output
        command = custom.split() if custom else ["parec", "--raw", "--format=s16le", f"--rate={RATE}", "--channels=1", "--latency-msec=30", "--client-name=Stellar"]
        if not custom and self.clean:
            command.append("--device=" + Echo.CLEAN)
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
                if self.clean and not self.echo.there():
                    self.route()   # (the canceller went away: it is started again, or the plain microphone is used)
                opened = time.time()
                self.mic = self.open()
                settle = opened + (0.6 if self.clean else 0.0)   # (the canceller's first moment is not sound of the room)
            except Exception as error:
                say({"error": "no microphone: " + str(error)[:160]})
                self.on = False
                continue
            self.h = np.zeros((1, 1, 128), dtype="float32")
            self.c = np.zeros((1, 1, 128), dtype="float32")
            self.tail = np.zeros(self.context, dtype="float32")
            before = collections.deque(maxlen=18)   # what was heard just before the first word
            lately = collections.deque(maxlen=16)   # the last half second over the voice: (speech, loud speech)
            sound, speaking, run, quiet, loud, partial, hushed_until = [], False, 0, 0, 0, 0.0, 0.0
            unsure, asked = False, False            # a sound over the voice that may be the voice's own: read before anyone is told
            while self.on:
                raw = self.mic.stdout.read(FRAME * 2)
                if len(raw) < FRAME * 2:
                    break
                frame = np.frombuffer(raw, dtype="<i2").astype("float32") / 32768.0
                likely = self.chance(frame) > 0.5
                # Through the canceller a little of the voice is left, and the detector does not weigh loudness.
                # Measured here: what is left of the voice is taken for speech in runs, but almost never loud
                # (two frames above 0.02 in half a second at most); someone speaking over the voice is cut
                # into by the canceller, so their loud frames come scattered, three to six in half a second
                # and never ten in a row. So over the voice (and just after it, while the room still rings) a
                # turn begins when half of the last half second was speech and three of its frames were loud.
                # That only makes it likely: what is left of the voice passes it now and then, so the half second
                # is read, and it is a person's when its words are not the voice's own (whose, someone_else).
                # With the voice quiet, a sound far below a voice begins none (a quiet room stays under 0.002).
                over = False
                if self.clean and not speaking:
                    level = float(np.sqrt(np.mean(frame * frame)))
                    over = self.voice.busy() or time.time() - self.voice.ended < 0.4
                    if over:
                        lately.append((likely, likely and level >= 0.02))
                    else:
                        lately.clear()
                        likely = likely and level >= 0.004
                # While its own voice sounds the ear is deaf, unless the person wears headphones (barge):
                # then a longer run of speech is asked for before it counts.
                talking = self.voice.busy()
                if self.auto and time.time() - self.checked > 5.0 and not speaking:
                    self.checked = time.time()   # (headphones can be put on or taken off during a talk)
                    threading.Thread(target=self.route, daemon=True).start()
                if talking and not self.barge and not speaking:
                    hushed_until = time.time() + 0.3   # (and a moment after, for the room to go quiet)
                if time.time() < max(hushed_until, settle) and not speaking:
                    before.clear()
                    run = 0
                    continue
                if not speaking:
                    before.append(frame)
                    run = run + 1 if likely else 0
                    begun = run >= (10 if talking else 4)
                    if over:
                        begun = sum(1 for heard, _ in lately if heard) >= 8 and sum(1 for _, loud in lately if loud) >= 3
                    if begun:
                        run = max(run, sum(1 for heard, _ in lately if heard))
                        lately.clear()
                        speaking, sound, quiet, loud, partial = True, list(before), 0, run, time.time()
                        before.clear()
                        self.newest += 1
                        unsure, asked = over, False
                        if not unsure:
                            say({"voice": True})
                    continue
                sound.append(frame)
                quiet = 0 if likely else quiet + 1
                loud += 1 if likely else 0
                if unsure:
                    verdict = self.verdicts.pop(self.newest, None)
                    if verdict:
                        unsure, partial = False, time.time()
                        say({"voice": True})   # a person: the voice gives way, and the turn goes on as any other
                    elif verdict is False or len(sound) * FRAME / RATE > 6:
                        speaking, unsure, run, sound = False, False, 0, []   # the voice's own words: nobody is told
                        continue
                    else:
                        if not asked and len(sound) * FRAME / RATE >= 0.9:
                            asked = True
                            threading.Thread(target=self.whose, args=(self.newest, np.concatenate(sound)), daemon=True).start()
                        continue
                ended = quiet * FRAME / RATE >= self.silence or len(sound) * FRAME / RATE > 60
                if ended:
                    speaking, run = False, 0
                    say({"voice": False})
                    self.jobs.put((self.newest, True, np.concatenate(sound), loud * FRAME / RATE))
                    sound = []
                elif time.time() - partial > 0.8 and self.jobs.empty():
                    partial = time.time()
                    self.jobs.put((self.newest, False, np.concatenate(sound), loud * FRAME / RATE))
            if speaking and not unsure:
                say({"voice": False})
                say({"heard": ""})
            if self.mic.poll() is None:
                self.mic.kill()
            elif self.on and time.time() - opened < 1.0:
                time.sleep(0.5)   # (a microphone that will not open is not asked for in a loop)
            if self.on and os.environ.get("STELLAR_LIVE_MIC"):
                self.on = False   # (a test's microphone ends with its file)

    def read(self, sound, final):
        """The words in a piece of sound and their language. Two passes: a quick one for what is shown
        while the person speaks, a careful one (a wider search, the talk's names, the talk's language)
        for the turn that is sent."""
        tongue = getattr(self, "tongue", None)
        if final and tongue and len(sound) / RATE >= 2.0:
            # The talk's language holds for short turns, and gives way only to a long one that is
            # clearly in the other: a person who speaks both changes when they like.
            try:
                other, sure, _ = self.model.detect_language(sound)
                if other != tongue and other in TONGUES and sure >= 0.9:
                    tongue = self.tongue = other
            except Exception:
                pass
        options = dict(condition_on_previous_text=False, vad_filter=False, language=tongue)
        if final:
            options.update(beam_size=5, hotwords=getattr(self, "words", "") or None)
        else:
            options.update(beam_size=1, without_timestamps=True)
        pieces, info = self.model.transcribe(sound, **options)
        pieces = list(pieces)
        language = info.language
        if not tongue and language not in TONGUES:
            # It speaks English and Spanish: a sound taken for anything else is read as the likelier of the two.
            odds = dict(info.all_language_probs or [])
            language = max(TONGUES, key=lambda one: odds.get(one, 0.0))
            pieces, info = self.model.transcribe(sound, **dict(options, language=language))
            pieces = list(pieces)
        kept = [piece for piece in pieces if sound_words(piece)]
        text = " ".join(piece.text.strip() for piece in kept).strip()
        if phantom(text, len(sound) / RATE):
            text = ""
        # The language of a talk is settled by its first clear turn: short turns ("sí", "ok, do it")
        # are the ones a guess gets wrong, so they are read in it.
        if final and not tongue and text and len(text.split()) >= 4 and info.language == language and info.language_probability >= 0.8:
            self.tongue = language
        return text, language

    def write(self):
        while True:
            number, final, sound, spoken = self.jobs.get()
            if not final and (number != self.newest or not self.jobs.empty()):
                continue   # a newer piece is waiting: this one is old
            text, language = "", ""
            if spoken >= 0.25:
                try:
                    text, language = self.read(sound, final)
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
        elif "words" in order:
            ear.expect(order["words"])
        elif "listen" in order:
            ear.listen(order["listen"], order.get("barge", False), order.get("silence", 0.6))
        elif order.get("unmute"):
            ear.unmute()
        elif order.get("stop"):
            voice.stop()
        elif order.get("say", "").strip():
            voice.waiting.put((voice.turn, order.get("id", 0), order["say"].strip(), order.get("lang")))
    voice.stop()
    ear.echo.stop()
    return 0


if __name__ == "__main__":
    code = main()
    sys.stdout.flush()
    os._exit(code)   # the GPU library does not always leave cleanly with its threads still up
