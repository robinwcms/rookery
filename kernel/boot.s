.set FLAGS, 0x7
.section .multiboot,"a"
.align 4
.long 0x1BADB002, FLAGS, -(0x1BADB002+FLAGS)
.long 0,0,0,0,0
.long 0, 1280, 800, 32
.section .bss
.align 16
stack: .skip 16384
stack_top:
.section .text
.global _start
_start:
  mov $stack_top,%esp
  push $0
  popf
  push %ebx
  push %eax
  call kmain
1: hlt
  jmp 1b
.global gdt_flush
gdt_flush:
  mov 4(%esp),%eax
  lgdt (%eax)
  mov $0x10,%ax
  mov %ax,%ds
  mov %ax,%es
  mov %ax,%fs
  mov %ax,%gs
  mov %ax,%ss
  ljmp $0x08,$1f
1: mov $0x28,%ax
  ltr %ax
  ret
.macro ISR n e
isr\n:
  .if \e == 0
  push $0
  .endif
  push $\n
  jmp isr_common
.endm
.altmacro
.macro GEN n
  .if (\n==8)||((\n>=10)&&(\n<=14))||(\n==17)||(\n==21)
  ISR \n 1
  .else
  ISR \n 0
  .endif
.endm
.set i,0
.rept 48
  GEN %i
  .set i,i+1
.endr
ISR 128 0
isr_common:
  pusha
  push %ds
  push %es
  push %fs
  push %gs
  mov $0x10,%ax
  mov %ax,%ds
  mov %ax,%es
  cld
  push %esp
  call interrupt
  add $4,%esp
.global iret_frame
iret_frame:
  pop %gs
  pop %fs
  pop %es
  pop %ds
  popa
  add $8,%esp
  iret
.global switch_stack
switch_stack:            # (u32*save,u32 next)
  mov 4(%esp),%eax
  mov 8(%esp),%edx
  push %ebp
  push %ebx
  push %esi
  push %edi
  mov %esp,(%eax)
  mov %edx,%esp
  pop %edi
  pop %esi
  pop %ebx
  pop %ebp
  ret
.section .rodata
.global isr_table
isr_table:
.macro ENT n
  .long isr\n
.endm
.set i,0
.rept 48
  ENT %i
  .set i,i+1
.endr
.long isr128
.noaltmacro
.macro BLOB name path
.balign 16
.global \name
.global \name\()_end
\name: .incbin "\path"
\name\()_end: .byte 0
.endm
BLOB brain_bin "build/brain.bin"
BLOB font_bin "build/font.bin"
BLOB quill_bin "build/quill.bin"
BLOB apps_bin "build/apps.bin"
.section .note.GNU-stack,"",@progbits
