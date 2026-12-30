# Rookery

A small operating system written from scratch for 32-bit x86, with AI agents built into the kernel.

You type what you want. An agent called rook works out what you mean, does it, and says what it did. The birds on the wire at the top of the screen are the agents that are running; one takes off when it is working and shows a red dot when it needs you.

## Try it

This makes one HTML file. Open it in a desktop browser. It needs nothing but Python, and has no Claude connection.

```bash
python3 tools/onefile.py
```

The file is `build/rookery.html`.

## Before you attach a disk

Rookery uses the first IDE disk it finds. It writes to a disk that is already its own, or that is empty where it would write. If there is anything else on the disk, it asks first, and no answer means no. That check is tested, but this is still a hobby system: give it a disk image, not a disk you care about.

## Run it in a virtual machine

You need `qemu-system-i386` and at least 24 MB of memory for the machine (128 is comfortable). After building:

```bash
qemu-system-i386 -m 128 -cdrom build/rookery.iso -boot d
```

To keep files between runs and connect Claude, start the machine:

```bash
make run
```

Then, in another terminal, start the bridge:

```bash
pip install anthropic && python3 tools/bridge.py
```

Sign in first: `ant auth login   # or set ANTHROPIC_API_KEY, ant CLI: https://platform.claude.com/docs/en/cli-sdks-libraries/cli/quickstart`. The bridge uses `claude-opus-5-6`, which needs 30-day data retention on your account, and turns on server-side fallbacks. API use is billed to you. Saying "stop" ends the request you are paying for.

## The agents

| Agent | Job |
| --- | --- |
| rook | Listens to you and acts for you |
| warden | Watches programs. Pauses one that is leaking memory, slows one that is hogging the processor, asks when a program wants your files or Claude |
| scribe | Saves files to disk, and says so when it can't |
| smith | Writes programs and repairs ones that crash (needs Claude) |
| standing agents | Ones you create: "every 10 minutes write the memory use to health.txt". They carry on after a restart |

Everything an agent does to files and programs goes through one function, `tool()` in `kernel/tools.c`. It checks what that agent is permitted to do, asks you before deleting or replacing something, writes to the journal, and keeps what is needed to undo. [SECURITY.md](SECURITY.md) says who is trusted with what, programs included.

## Two ways of thinking

1. **On the machine.** A 323,000-weight neural network (two bidirectional GRU layers) is compiled into the kernel. It turns a sentence into an action in a few milliseconds with no network. It knows 28 kinds of request. If it is unsure, it says so. Fixed rules handle what shouldn't depend on a guess: the exact words of a note, dates, sums, and sentences that ask for nothing, such as "don't delete todo.txt".
2. **Claude, if connected.** Open-ended requests go over a serial line to Claude, which replies with actions. The kernel runs them through the same gate. Without Claude, everything except writing programs and open questions still works.

## Things to say

| | |
| --- | --- |
| Notes | `make a note called trip saying bring socks`, `add milk to shopping`, `edit trip` (Ctrl+Z undoes, Ctrl+S saves) |
| Undo | `undo`, `redo`, `reset snake` puts a bundled program back |
| Time | `remind me tomorrow at 9 to call mum`, `every monday at 8 write the time to log.txt` |
| Sums | `what is 18% of 240`, `3 + 4 squared`, `square root of 81` |
| Questions | Type the words on the button, or `yes` and `no`. `stop` cancels |
| The machine | `save now`, `restart`, `shut down` |

## Build it

GCC with 32-bit support (`gcc-multilib`), GRUB, xorriso, mtools, QEMU, and Python with Pillow for the tests.

```bash
make iso
```

```bash
make test
```

| Command | What it does |
| --- | --- |
| `make test-web` | tests the browser version (Node and Playwright) |
| `make eval` | scores the on-device model with the kernel's own code |
| `make results` | measures start-up, answer times and accuracy, and writes [RESULTS.md](RESULTS.md) |
| `make web` | copies a new kernel to `web/` and makes the single HTML file |
| `make font` | makes `data/font.bin` again (Pillow, fonttools, brotli) |
| `make brain` | trains the model again (PyTorch) |

## What is in here

- `kernel/` boot, memory, scheduler, drivers, files, graphics, desktop. The agents: `tools.c` (what they can do), `ask.c` (questions), `words.c` and `when.c` (rules about wording and time), `brain.c` (the network), `link.c` (the host), `claude.c` (the larger model), `rook.c`, `agents.c`
- `user/quill.c` the interpreter that every program runs in, in ring 3 with its own address space
- `apps/` programs, written in Quill
- `brain/` training data generator, trainer and hand-written test phrases; `data/` the trained model and the font
- `tests/`, `tools/test.py` the tests
- `web/` the page that boots the same kernel in a browser with v86
- `tools/` Claude bridge, font and sprite rasteriser, packers

## Limits

- No networking, sound, USB or multi-core support. It drives PS/2 keyboards and mice, IDE disks and a linear framebuffer, so virtual machines are the right place for it; real hardware is untested.
- Up to 128 files, about 2 MB in total. A write that would not fit is refused.
- The screen shows Latin-1: English and most western European languages. Other characters become `?`, and it says so.
- The editor has no selection or copy.
- In the browser, a program with the keyboard sees keys by their place on a US keyboard. Everywhere else your own layout is used. Characters typed with a dead key may not arrive.
- After a restart the last 8 file changes can still be undone; changes to reminders and agents can't.

The v86 emulator (BSD-2-Clause) and the Atkinson Hyperlegible Next fonts (SIL OFL) belong to their authors; licences are alongside them.
