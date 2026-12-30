CC=gcc
CF=-m32 -std=gnu11 -O2 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-strict-aliasing -fno-builtin -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-parentheses -Ikernel
KF=$(CF) -mgeneral-regs-only -fno-omit-frame-pointer
SRC=lib arch proc fs undo gfx ui when words tools ask link claude rook agents main
OBJ=$(SRC:%=build/%.o) build/brain.o build/boot.o
all: build/rookery.elf
build:
	mkdir -p build
iso: build/rookery.iso
build/%.o: kernel/%.c kernel/k.h kernel/agents.h | build
	$(CC) $(KF) -c $< -o $@
build/brain.o: kernel/brain.c kernel/k.h | build
	$(CC) $(CF) -msse2 -mfpmath=sse -mstackrealign -c $< -o $@
build/quill.bin: user/quill.c user/user.ld | build
	$(CC) $(CF) -msse2 -mfpmath=sse -T user/user.ld -nostdlib -static -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments user/quill.c -lgcc -o build/quill.elf
	objcopy -O binary --set-section-flags .all=alloc,load,contents build/quill.elf $@
build/apps.bin: $(wildcard apps/*) tools/packapps.py | build
	python3 tools/packapps.py
build/boot.o: kernel/boot.s data/brain.bin data/font.bin build/quill.bin build/apps.bin
	$(CC) -m32 -c $< -o $@
build/rookery.elf: $(OBJ) kernel/link.ld
	ld -m elf_i386 -T kernel/link.ld --no-warn-rwx-segments -o $@ $(OBJ) $$($(CC) -m32 -print-libgcc-file-name)
build/rookery.iso: build/rookery.elf
	mkdir -p build/iso/boot/grub
	cp build/rookery.elf build/iso/boot/
	printf 'set timeout=0\ninsmod all_video\nmenuentry "Rookery" { multiboot /boot/rookery.elf\nset gfxpayload=keep\nboot }\n' > build/iso/boot/grub/grub.cfg
	grub-mkrescue -o $@ build/iso
build/disk.img: | build
	truncate -s 5M $@
run: iso build/disk.img
	qemu-system-i386 -m 128 -cdrom build/rookery.iso -boot d -drive file=build/disk.img,format=raw,if=ide,index=0 -serial stdio -serial unix:build/link.sock,server,nowait
test: build/rookery.elf eval
	python3 tools/test.py
# the web version, in a real browser: needs Node and Playwright
test-web: build/rookery.elf
	cmp build/rookery.elf web/rookery.bin
	node tests/browser.js
# how well the on-device model does, using the kernel's own code; no PyTorch
eval: | build
	$(CC) -m32 -no-pie -std=gnu11 -O2 -fno-builtin -fno-strict-aliasing -msse2 -mfpmath=sse -mstackrealign -Ikernel -w \
		tests/eval.c kernel/brain.c kernel/words.c kernel/lib.c -Wl,--format=binary data/brain.bin -Wl,--format=default \
		-Wl,--defsym=brain_bin=_binary_data_brain_bin_start -Wl,-z,noexecstack -o build/eval
	./build/eval
# start-up time, answer time and accuracy, written to RESULTS.md
results: build/rookery.elf
	python3 tools/results.py
# the page's copy of the kernel, and the page as a single file
web: build/rookery.elf
	cp build/rookery.elf web/rookery.bin
	python3 tools/onefile.py
# data/ is kept with the source. These make it again: font needs Pillow, fonttools and brotli, brain needs PyTorch
font: | build
	python3 tools/mkfont.py
brain: | build
	python3 brain/train.py 6500
.PHONY: all iso run test test-web eval results web font brain
