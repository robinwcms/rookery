"""Drive Rookery in QEMU: keyboard, pointer, serial link, screenshots."""
import atexit
import json
import os
import re
import socket
import subprocess
import tempfile
import threading
import time

SHIFT = {'!': '1', '@': '2', '#': '3', '$': '4', '%': '5', '^': '6', '&': '7', '*': '8', '(': '9', ')': '0',
         '_': 'minus', '+': 'equal', '{': 'bracket_left', '}': 'bracket_right', ':': 'semicolon',
         '"': 'apostrophe', '<': 'comma', '>': 'dot', '?': 'slash', '|': 'backslash', '~': 'grave_accent'}
PLAIN = {' ': 'spc', '\n': 'ret', '.': 'dot', ',': 'comma', '/': 'slash', "'": 'apostrophe', '-': 'minus',
         '=': 'equal', ';': 'semicolon', '[': 'bracket_left', ']': 'bracket_right', '\\': 'backslash',
         '`': 'grave_accent'}


def with_code(reply, body):
    """Stand-ins for Claude write plain <act> blocks. Give them the code this conversation asks for.

    A reply that starts with RAW: is sent as it is, which is how a quoted block would arrive."""
    if reply.startswith("RAW:"):
        return reply[4:]
    code = re.search(r"<act-(\w+) tool=", body)
    if not code:
        return reply
    return re.sub(r"<act tool=", f"<act-{code[1]} tool=", reply).replace("</act>", f"</act-{code[1]}>")


class VM:
    def __init__(self, disk=None, size="1280x800", brain=None, mem=128, iso=None, kernel=None, wait="ready in", link=True):
        self.dir = tempfile.mkdtemp()
        self.log = self.dir + "/log"
        self.brain = brain  # called with (who, body), returns what Claude would
        self.hear = []      # everything the kernel sent over the link
        self.lock = threading.Lock()
        self.spoken = []
        self.ids = []       # the first line of every question
        self.mute = False   # don't read the link, as if the host had stopped
        kernel = kernel or os.environ.get("ROOKERY_KERNEL", "build/rookery.elf")
        boot = ["-cdrom", iso, "-boot", "d"] if iso else ["-kernel", kernel, "-append", "video=" + size]
        drive = ["-drive", f"file={disk},format=raw,if=ide,index=0"] if disk else []
        self.p = subprocess.Popen(
            ["qemu-system-i386", "-m", str(mem), "-display", "none", "-serial", "file:" + self.log,
             "-serial", f"unix:{self.dir}/link,server,nowait", "-qmp", f"unix:{self.dir}/qmp,server,nowait",
             "-no-reboot"] + boot + drive, stderr=subprocess.DEVNULL)
        atexit.register(self.p.kill)
        for _ in range(100):
            try:
                self.q = socket.socket(socket.AF_UNIX)
                self.q.connect(self.dir + "/qmp")
                break
            except OSError:
                time.sleep(.05)
        self.f = self.q.makefile("rw")
        self.f.readline()
        self.cmd("qmp_capabilities")
        if link:
            self.l = socket.socket(socket.AF_UNIX)
            self.l.connect(self.dir + "/link")
            threading.Thread(target=self._link, daemon=True).start()
        if wait:
            self.wait(wait, 20)

    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n")
        self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r:
                return r

    def text(self):
        return open(self.log, encoding="latin-1").read()

    def wait(self, pat, t=10, after=0):
        end = time.time() + t
        while time.time() < end:
            m = re.search(pat, self.text()[after:])
            if m:
                return m
            if self.p.poll() is not None:
                break
            time.sleep(.03)
        raise AssertionError(f"timed out waiting for {pat!r}; log tail:\n" + self.text()[-1500:])

    def mark(self):
        return len(self.text())

    def key(self, k):
        self.cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k.split("+")], **{"hold-time": 1})

    def type(self, t):
        for c in t:
            k = PLAIN.get(c) or ("shift+" + SHIFT[c] if c in SHIFT else "shift+" + c.lower() if c.isupper() else c)
            self.key(k)
            time.sleep(.004)

    def say(self, t, pat=None, to=10):
        m = self.mark()
        self.key("esc")
        self.type(t + "\n")
        return self.wait(pat, to, m) if pat else None

    def tell(self, t, pat=None, to=10):
        """Like say, but the whole line at once, for tests that need many of them."""
        m = self.mark()
        b = b"\x1b" + t.encode("latin-1") + b"\n"
        self.send(b"@K %d\n" % len(b) + b)
        return self.wait(pat, to, m) if pat else None

    def shot(self, f):
        self.cmd("screendump", filename=os.path.abspath(f), format="png")
        time.sleep(.15)

    def send(self, b):
        with self.lock:
            self.l.sendall(b if isinstance(b, bytes) else b.encode())

    def click(self, x, y):
        self.send(f"@P {x} {y} 0\n@P {x} {y} 1\n")
        time.sleep(.08)
        self.send(f"@P {x} {y} 0\n")
        time.sleep(.05)

    def _link(self):
        r = self.l.makefile("rb")
        for h in r:
            if h.startswith(b"@Q"):
                part = h.split()  # @Q id who [sum] len
                body = r.read(int(part[-1])).decode("latin-1")
                who = part[2].decode()
                self.ids.append(h.decode())
                self.hear.append((who, body))
                if self.brain and not self.mute:
                    threading.Thread(target=self._answer, args=(int(part[1]), who, body), daemon=True).start()
            elif h.startswith(b"@M"):  # the conversation as text, sent only if it was asked for
                self.spoken.append(r.read(int(h.split()[-1])).decode("latin-1"))
            else:
                self.hear.append(("", h.decode("latin-1").strip()))

    def _answer(self, i, who, body):
        a = with_code(self.brain(who, body), body).encode("latin-1")
        try:
            self.send(b"@A %d %d\n" % (i, len(a)) + a)
        except OSError:
            pass  # the machine was switched off meanwhile

    def close(self):
        self.p.terminate()
        self.p.wait()
