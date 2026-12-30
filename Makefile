CC=gcc
CF=-m32 -std=gnu11 -O2 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-strict-aliasing -fno-builtin -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-parentheses -Ikernel
KF=$(CF) -mgeneral-regs-only
SRC=lib arch proc fs gfx ui agents main
OBJ=$(SRC:%=build/%.o) build/brain.o build/boot.o
all: build/rookery.elf
iso: build/rookery.iso
build/%.o: kernel/%.c kernel/k.h
	$(CC) $(KF) -c $< -o $@
build/brain.o: kernel/brain.c kernel/k.h
	$(CC) $(CF) -msse2 -mfpmath=sse -mstackrealign -c $< -o $@
build/quill.bin: user/quill.c user/user.ld
	$(CC) $(CF) -msse2 -mfpmath=sse -T user/user.ld -nostdlib -static -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments user/quill.c -lgcc -o build/quill.elf
	objcopy -O binary --set-section-flags .all=alloc,load,contents build/quill.elf $@
build/apps.bin: $(wildcard apps/*) tools/packapps.py
	python3 tools/packapps.py
build/font.bin: tools/mkfont.py
	python3 tools/mkfont.py
build/brain.bin:
	python3 brain/train.py 6500
build/boot.o: kernel/boot.s build/brain.bin build/font.bin build/quill.bin build/apps.bin
	$(CC) -m32 -c $< -o $@
build/rookery.elf: $(OBJ) kernel/link.ld
	ld -m elf_i386 -T kernel/link.ld --no-warn-rwx-segments -o $@ $(OBJ) $$($(CC) -m32 -print-libgcc-file-name)
build/rookery.iso: build/rookery.elf
	mkdir -p build/iso/boot/grub && cp build/rookery.elf build/iso/boot/ && printf 'set timeout=0\ninsmod all_video\nmenuentry "Rookery" { multiboot /boot/rookery.elf\nset gfxpayload=keep\nboot }\n' > build/iso/boot/grub/grub.cfg && grub-mkrescue -o $@ build/iso 2>/dev/null
build/disk.img:
	truncate -s 5M $@
run: iso build/disk.img
	qemu-system-i386 -m 128 -cdrom build/rookery.iso -boot d -drive file=build/disk.img,format=raw,if=ide,index=0 -serial stdio -serial unix:build/link.sock,server,nowait
test: build/rookery.elf
	python3 tools/test.py
.PHONY: all iso run test
