# Rookery

A small operating system written from scratch for 32-bit x86, with AI agents built into the kernel.

You type what you want. An agent called rook works out what you mean, does it, and says what it did. The birds on the wire at the top of the screen are the agents that are running; one takes off when it is working and shows a red dot when it needs you.

## The agents

| Agent | Job |
| --- | --- |
| rook | Listens to you and acts for you |
| warden | Watches programs. Pauses one that is leaking memory, slows one that is hogging the processor |
| scribe | Saves files to disk |
| smith | Writes programs and repairs ones that crash (needs Claude) |
| standing agents | Ones you create: "every 10 minutes write the memory use to health.txt" |

Every action goes through one function, `tool()` in `kernel/agents.c`. It checks what that agent is permitted to do, asks you before deleting anything, writes to the journal, and keeps what is needed to undo. Standing agents can read, write and tell you things. They can't delete files, run programs or create more agents.

## Two ways of thinking

1. **On the machine.** A 323,000-weight neural network (two bidirectional GRU layers) is compiled into the kernel. It turns a sentence into an action in a few milliseconds with no network. It knows 28 kinds of request. If it is unsure, it says so.
2. **Claude, if connected.** Open-ended requests go over a serial line to Claude, which replies with tool calls. The kernel runs them through the same gate. Without Claude, everything except writing programs and open questions still works.

## Run it

Quickest: open `build/rookery.html` in a desktop browser (`python3 tools/onefile.py` makes it). It has no Claude connection.

Or in a virtual machine:

You need `qemu-system-i386`.

```bash
qemu-system-i386 -m 128 -cdrom build/rookery.iso -boot d
```

To keep files between runs and connect Claude:

```bash
make run
```

```bash
pip install anthropic && python3 tools/bridge.py
```

Sign in first: `ant auth login   # or set ANTHROPIC_API_KEY, ant CLI: https://platform.claude.com/docs/en/cli-sdks-libraries/cli/quickstart`. The bridge uses `claude-opus-5-6`, which needs 30-day data retention on your account, and turns on server-side fallbacks. API use is billed to you.

## Build it

GCC with 32-bit support, GRUB, xorriso, mtools and Python with Pillow, fonttools and brotli. PyTorch only if you retrain the model.

```bash
make iso
```

```bash
make test
```

## What is in here

- `kernel/` boot, memory, scheduler, drivers, files, graphics, desktop, the neural network, the agents
- `user/quill.c` the interpreter that every program runs in, in ring 3 with its own address space
- `apps/` programs, written in Quill
- `brain/` training data generator, trainer and hand-written test phrases
- `web/` the page that boots the same kernel in a browser with v86
- `tools/` test suite, Claude bridge, font and sprite rasteriser

## Limits

No networking, sound, USB or multi-core support. It drives PS/2 keyboards and mice, IDE disks and a linear framebuffer, so virtual machines are the right place for it; real hardware is untested. Files are limited to 128, about 2 MB in total. The screen shows ASCII only.

The v86 emulator (BSD-2-Clause) and the Atkinson Hyperlegible Next fonts (SIL OFL) belong to their authors; licences are alongside them.
