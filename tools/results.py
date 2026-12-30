"""Measure Rookery in QEMU and write RESULTS.md. Takes about a minute."""
import platform
import re
import statistics
import subprocess
import sys
import time

sys.path.insert(0, "tools")
from test import linked, examine, programs
from vm import VM


def replies(v, n=20):
    """Milliseconds from pressing Enter to the answer in the log."""
    out = []
    for i in range(n):
        m = v.mark()
        v.send(b"@K 7\n\x1b%2d + 1" % i)
        time.sleep(.05)
        t = time.time()
        v.send(b"@K 1\n\n")
        while f"|{i + 1}\n" not in v.text()[m:]:
            assert time.time() - t < 20, "no answer:\n" + v.text()[-800:]
            time.sleep(.001)
        out.append((time.time() - t) * 1000)
    return statistics.median(out), max(out)


boots = []
for _ in range(5):
    v = VM()
    boots.append(int(re.search(r"ready in (\d+) ms", v.text())[1]))
    v.close()
busy = 'window("B", 400, 300)\nwhile true { clear(0xff0000) }'
v = linked(brain=programs(busy=busy))
idle = replies(v)
for s in ("open snake", "what's in my files", "delete todo.txt", "remind me in 20 minutes to stretch"):
    v.tell(s, r"think\|.*")
think = [int(x) / 1000 for x in re.findall(r"think\|\w+\|\d+\|(\d+) us", v.text())]
examine(v, "busy", r"write_program\|busy")
time.sleep(3)
load = replies(v)
v.close()
model = subprocess.run(["make", "-s", "eval"], capture_output=True, text=True, check=True).stdout
size = len(open("build/rookery.elf", "rb").read())
open("RESULTS.md", "w").write(f"""# Measured results

Written by `make results` on {time.strftime("%-d %B %Y")}: QEMU without hardware acceleration, {platform.machine()} host, 128 MB.

| | |
| --- | --- |
| Kernel | {size / 1e6:.2f} MB, everything included |
| From kernel start to ready | {statistics.median(boots)} ms (median of 5) |
| Understanding a sentence on the machine | {statistics.median(think):.1f} ms (median of {len(think)}) |
| Answer to a sum, nothing else running | {idle[0]:.0f} ms (slowest of 20: {idle[1]:.0f} ms) |
| The same, with a program that draws without a pause | {load[0]:.0f} ms (slowest of 20: {load[1]:.0f} ms) |

## The on-device model

"Unseen" is 60 requests written before the first model was finished and never trained on. It is a small set, written by the same
author as the training data, so expect less from people who word things differently.

```
{model.strip()}
```
""")
print(open("RESULTS.md").read())
