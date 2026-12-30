"""Connect a Rookery virtual machine to Claude.

The agent loop, the tools and the permissions all live in the kernel. This only carries text: the
kernel sends a conversation over its second serial port, this asks Claude and sends the words back.

    pip install anthropic
    python3 tools/bridge.py            # while `make run` is running

Sign in first with `ant auth login`, or set ANTHROPIC_API_KEY.
"""
import socket
import sys
import threading
import time
import unicodedata
import zlib

import anthropic

MODEL = "claude-opus-5-6"
PLAIN = str.maketrans({"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"', "\u2013": "-", "\u2014": "-",
                       "\u2212": "-", "\u2026": "...", "\u2022": "-", "\u00a0": " ", "\u20ac": "EUR"})
LOST = "\n(Some characters in this answer can't be shown here, and became ?.)"


def latin(s):
    """The kernel's font has the Latin-1 characters. Returns the text and whether something was replaced."""
    out, lost = [], False
    for c in unicodedata.normalize("NFC", s.translate(PLAIN)):
        if c in "\n\t" or " " <= c <= "~" or "\u00a1" <= c <= "\u00ff":
            out.append(c)
            continue
        d = "".join(x for x in unicodedata.normalize("NFKD", c) if " " <= x <= "~")
        lost |= not d and not unicodedata.combining(c) and c != "\r"
        out.append(d or ("" if unicodedata.combining(c) or c == "\r" else "?"))
    return "".join(out), lost


def turns(b):
    out, i = [], 0
    while i < len(b):
        j = b.index(b"\n", i)
        r, n = b[i:j].split()
        n = int(n)
        out.append((r.decode(), b[j + 1:j + 1 + n].decode("latin-1")))
        i = j + 2 + n
    return out


def to_request(body):
    system, msgs = "", []
    for r, t in turns(body):
        if r == "S":
            system = t
            continue
        role = "assistant" if r == "A" else "user"
        if msgs and msgs[-1]["role"] == role:
            msgs[-1]["content"] += "\n" + t
        else:
            msgs.append({"role": role, "content": t})
    while msgs and msgs[0]["role"] == "assistant":
        msgs.pop(0)
    return system, msgs


class Stopped(Exception):
    pass


def ask(client, who, body, stopped):
    system, msgs = to_request(body)
    # `fallbacks` lets the API retry on another model if this one declines a request
    with client.beta.messages.stream(model=MODEL, max_tokens=32000, system=system, messages=msgs,
                                     thinking={"type": "adaptive"},
                                     output_config={"effort": "low" if who == "app" else "medium"},
                                     cache_control={"type": "ephemeral"},
                                     betas=["server-side-fallback-2026-07-01"], fallbacks="default") as s:
        for _ in s:
            if stopped.is_set():  # leaving the block closes the connection, which ends the request
                raise Stopped
        r = s.get_final_message()
    if r.stop_reason == "refusal":
        raise RuntimeError("Claude declined this request.")
    if r.stop_reason == "max_tokens":
        raise RuntimeError("The answer was too long and was cut off.")
    return "".join(b.text for b in r.content if b.type == "text")


def local_time():
    now = time.localtime()
    return int(time.time()) + now.tm_gmtoff


class Bridge:
    def __init__(self, sock, client):
        self.sock, self.client = sock, client
        self.lock = threading.Lock()
        self.running = {}  # id: Event, set to stop the request
        self.answers = {}  # id: the frame, in case it has to be sent again

    def send(self, b):
        with self.lock:
            for i in range(0, len(b), 1024):
                self.sock.sendall(b[i:i + 1024])

    def work(self, i, who, body, stopped):
        try:
            k, t = "A", ask(self.client, who, body, stopped)
        except Stopped:
            print(f"[{who}] stopped")
            return
        except anthropic.AuthenticationError:
            k, t = "E", "Claude did not accept the sign-in. Check the bridge's credentials."
        except anthropic.RateLimitError:
            k, t = "E", "Claude's rate limit was reached. Try again in a minute."
        except anthropic.APIConnectionError:
            k, t = "E", "Claude could not be reached from the host."
        except anthropic.APIStatusError as e:
            k, t = "E", f"Claude returned an error ({e.status_code})."
        except Exception as e:
            k, t = "E", str(e)
        finally:
            self.running.pop(i, None)
        t, lost = latin(t)
        b = (t + (LOST if lost and who != "app" else "")).encode("latin-1") or b"(empty answer)"
        print(f"[{who}] {'answered' if k == 'A' else 'error'}, {len(b)} bytes")
        frame = b"@%s %d %d %d\n" % (k.encode(), i, zlib.adler32(b), len(b)) + b
        self.answers[i] = frame
        for old in sorted(self.answers)[:-8]:
            self.answers.pop(old, None)
        self.send(frame)

    def clock(self):
        while True:
            try:
                self.send(b"@T %d\n" % local_time())
            except OSError:
                return
            time.sleep(60)

    def read_body(self, n):
        """n bytes, or None if the rest doesn't come: bytes can go missing on a serial line."""
        b = b""
        self.sock.settimeout(1.5)
        try:
            while len(b) < n:
                part = self.sock.recv(n - len(b))
                if not part:
                    return None
                b += part
        except TimeoutError:
            return None
        finally:
            self.sock.settimeout(None)
        return b

    def line(self):
        b = b""
        while not b.endswith(b"\n"):
            c = self.sock.recv(1)
            if not c:
                return None
            b += c
        return b

    def question(self, p):
        i, who, n = int(p[1]), p[2].decode(), int(p[-1])
        body = self.read_body(n)
        if body is None or (len(p) > 4 and zlib.adler32(body) != int(p[3])):
            print(f"[{who}] damaged on the way, asking for it again")
            return self.send(b"@N %d\n" % i)
        self.send(b"@G %d\n" % i)
        if i in self.answers:
            return self.send(self.answers[i])
        if i not in self.running:
            stopped = self.running[i] = threading.Event()
            threading.Thread(target=self.work, args=(i, who, body, stopped), daemon=True).start()

    def serve(self):
        self.send(b"\n@L 1 Claude\n")
        threading.Thread(target=self.clock, daemon=True).start()
        print("connected")
        try:
            while h := self.line():
                p = h.split()
                if h.startswith(b"@Q") and len(p) >= 4:
                    self.question(p)
                elif h.startswith(b"@B"):  # still here
                    self.send(b"@B\n")
                elif h.startswith(b"@C") and int(p[1]) in self.running:
                    self.running[int(p[1])].set()
                elif h.startswith(b"@R") and int(p[1]) in self.answers:
                    self.send(self.answers[int(p[1])])
            print("the machine has stopped")
        except KeyboardInterrupt:
            pass
        finally:
            try:
                self.send(b"\n@L 0\n")  # so that Rookery knows at once
            except OSError:
                pass


if __name__ == "__main__":
    s = socket.socket(socket.AF_UNIX)
    s.connect(sys.argv[1] if len(sys.argv) > 1 else "build/link.sock")
    Bridge(s, anthropic.Anthropic()).serve()
