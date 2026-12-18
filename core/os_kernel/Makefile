# ViNext-OS v8.0 — Freestanding Bare-Metal Kernel & Image Makefile (0 libc)
OUT       ?= ../../build/os
MKIMAGE   ?= $(OUT)/vinos_mkimage
CC        ?= gcc
LD        ?= ld
OBJCOPY   ?= objcopy
ARM64_CC  := $(shell command -v aarch64-linux-gnu-gcc 2>/dev/null)
ARM64_LD  := $(shell command -v aarch64-linux-gnu-ld 2>/dev/null)
ARM64_OC  := $(shell command -v aarch64-linux-gnu-objcopy 2>/dev/null)
RV64_CC   := $(shell command -v riscv64-linux-gnu-gcc 2>/dev/null)
RV64_LD   := $(shell command -v riscv64-linux-gnu-ld 2>/dev/null)
MINGW_CC  := $(shell command -v x86_64-w64-mingw32-gcc 2>/dev/null)

KCOMMON := kernel.c mmu_cap.c sched_rt.c fdt.c syscall_posix.c phantom_shell.c

COMMON_KFLAGS := -std=c11 -Os -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                 -fno-pic -fno-pie -fno-asynchronous-unwind-tables -fno-unwind-tables \
                 -fno-tree-loop-distribute-patterns -DVINOS_FREESTANDING=1 -Wall -Wextra -Werror
X64_CFLAGS := $(COMMON_KFLAGS) -march=x86-64 -mtune=generic -mgeneral-regs-only -mno-red-zone \
              -mno-sse -mno-sse2 -mno-mmx -mno-avx -mno-80387 \
              -fcf-protection=none -fno-stack-clash-protection
A64_CFLAGS := $(COMMON_KFLAGS) -march=armv8-a -mgeneral-regs-only -mbranch-protection=none
RV64_CFLAGS := $(COMMON_KFLAGS) -mcmodel=medany

.PHONY: all clean

all: $(OUT)/ViNext-OS-x64.iso $(OUT)/ViNext-OS-arm64.img $(OUT)/rv64.stamp

$(OUT):
	@mkdir -p $(OUT)/x64 $(OUT)/arm64 $(OUT)/rv64

$(MKIMAGE): mkimage.c | $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror mkimage.c -o $@

$(OUT)/x64/%.o: %.c kernel.h ../../targets/phantom_edition.h | $(OUT)
	$(CC) $(X64_CFLAGS) -c $< -o $@

$(OUT)/x64/idt_apic.o: arch/x86_64/idt_apic.c kernel.h ../../targets/phantom_edition.h | $(OUT)
	$(CC) $(X64_CFLAGS) -c $< -o $@

$(OUT)/x64/isr.o: arch/x86_64/isr.S | $(OUT)
	$(CC) $(X64_CFLAGS) -c $< -o $@

$(OUT)/x64/boot_eltorito.o: arch/x86_64/boot_eltorito.S | $(OUT)
	$(CC) $(X64_CFLAGS) -c $< -o $@

$(OUT)/x64/boot_mb2.o: arch/x86_64/boot_mb2.S | $(OUT)
	$(CC) $(X64_CFLAGS) -c $< -o $@

X64_OBJS := $(patsubst %.c,$(OUT)/x64/%.o,$(KCOMMON)) $(OUT)/x64/idt_apic.o $(OUT)/x64/isr.o

$(OUT)/vinext_os_x64_flat.elf: $(OUT)/x64/boot_eltorito.o $(X64_OBJS) arch/x86_64/linker_flat.ld
	$(LD) -m elf_x86_64 -nostdlib -z noexecstack -T arch/x86_64/linker_flat.ld $(OUT)/x64/boot_eltorito.o $(X64_OBJS) -o $@

$(OUT)/vinext_os_x64.bin: $(OUT)/vinext_os_x64_flat.elf
	$(OBJCOPY) -O binary $< $@
	@echo "[vinext-os] x86-64 El Torito flat binary: $$(wc -c < $@) bytes"

$(OUT)/vinext_os_x64.elf: $(OUT)/x64/boot_mb2.o $(X64_OBJS) arch/x86_64/linker_mb2.ld
	$(LD) -m elf_x86_64 -nostdlib -z noexecstack -T arch/x86_64/linker_mb2.ld $(OUT)/x64/boot_mb2.o $(X64_OBJS) -o $@

$(OUT)/uefi.stamp: arch/x86_64/uefi_stub.c | $(OUT)
	@if [ -n "$(MINGW_CC)" ]; then \
		$(MINGW_CC) -std=c11 -Os -ffreestanding -fno-stack-protector -mno-red-zone -Wall -Wextra -Werror -c arch/x86_64/uefi_stub.c -o $(OUT)/x64/uefi_stub.o && \
		$(MINGW_CC) -nostdlib -Wl,--dll -shared -Wl,--subsystem,10 -e efi_main $(OUT)/x64/uefi_stub.o -o $(OUT)/BOOTX64.EFI && \
		echo "[vinext-os] UEFI stub BOOTX64.EFI: $$(wc -c < $(OUT)/BOOTX64.EFI) bytes"; \
	else \
		$(CC) -std=c11 -Os -ffreestanding -Wall -Wextra -Werror -fsyntax-only arch/x86_64/uefi_stub.c && \
		echo "[vinext-os] UEFI stub syntax OK (x86_64-w64-mingw32-gcc absent; skipping PE32+ link)"; \
	fi
	@touch $@

$(OUT)/ViNext-OS-x64.iso: $(MKIMAGE) $(OUT)/vinext_os_x64.bin $(OUT)/vinext_os_x64.elf $(OUT)/uefi.stamp
	@printf 'set timeout=0\nset default=0\nmenuentry "ViNext-OS v8.0" {\n  multiboot2 /KERNEL.ELF\n  boot\n}\n' > $(OUT)/grub.cfg
	@printf 'ViNext-OS v8.0 Genesis-Reality\nEdition: 1 (Standalone Bare-Metal OS)\nEdition ABI: 0x02010001\nLauncher Edition: 2 (shared runtime contract, userspace-only)\nArch: x86_64\nLibc: none (freestanding)\n' > $(OUT)/manifest.txt
	$(MKIMAGE) iso $@ $(OUT)/vinext_os_x64.bin \
		KERNEL.ELF:$(OUT)/vinext_os_x64.elf \
		BOOTX64.EFI:$(OUT)/BOOTX64.EFI \
		GRUB.CFG:$(OUT)/grub.cfg \
		MANIFEST.TXT:$(OUT)/manifest.txt

$(OUT)/ViNext-OS-arm64.img: $(MKIMAGE) $(KCOMMON) kernel.h ../../targets/phantom_edition.h arch/arm64/boot_arm64.S arch/arm64/gic.c arch/arm64/linker_arm64.ld
	@if [ -n "$(ARM64_CC)" ] && [ -n "$(ARM64_LD)" ] && [ -n "$(ARM64_OC)" ]; then \
		for f in $(KCOMMON); do \
			$(ARM64_CC) $(A64_CFLAGS) -c $$f -o $(OUT)/arm64/$$(basename $$f .c).o || exit 1; \
		done; \
		$(ARM64_CC) $(A64_CFLAGS) -c arch/arm64/boot_arm64.S -o $(OUT)/arm64/boot_arm64.o && \
		$(ARM64_CC) $(A64_CFLAGS) -c arch/arm64/gic.c -o $(OUT)/arm64/gic.o && \
		$(ARM64_LD) -nostdlib -z noexecstack -z max-page-size=4096 -T arch/arm64/linker_arm64.ld $(OUT)/arm64/boot_arm64.o $(OUT)/arm64/gic.o $(patsubst %.c,$(OUT)/arm64/%.o,$(KCOMMON)) -o $(OUT)/vinext_os_arm64.elf && \
		$(ARM64_OC) -O binary $(OUT)/vinext_os_arm64.elf $(OUT)/vinext_os_arm64.bin && \
		$(MKIMAGE) arm64 $@ --bin $(OUT)/vinext_os_arm64.bin; \
	else \
		$(MKIMAGE) arm64 $@; \
	fi

$(OUT)/rv64.stamp: $(KCOMMON) kernel.h ../../targets/phantom_edition.h arch/riscv64/boot_rv64.S arch/riscv64/sbi_uart.c arch/riscv64/linker_rv64.ld | $(OUT)
	@if [ -n "$(RV64_CC)" ] && [ -n "$(RV64_LD)" ]; then \
		for f in $(KCOMMON); do \
			$(RV64_CC) $(RV64_CFLAGS) -c $$f -o $(OUT)/rv64/$$(basename $$f .c).o || exit 1; \
		done; \
		$(RV64_CC) $(RV64_CFLAGS) -c arch/riscv64/boot_rv64.S -o $(OUT)/rv64/boot_rv64.o && \
		$(RV64_CC) $(RV64_CFLAGS) -c arch/riscv64/sbi_uart.c -o $(OUT)/rv64/sbi_uart.o && \
		$(RV64_LD) -nostdlib -z noexecstack -T arch/riscv64/linker_rv64.ld $(OUT)/rv64/boot_rv64.o $(OUT)/rv64/sbi_uart.o $(patsubst %.c,$(OUT)/rv64/%.o,$(KCOMMON)) -o $(OUT)/vinext_os_rv64.elf && \
		echo "[vinext-os] RISC-V 64 ELF: $$(wc -c < $(OUT)/vinext_os_rv64.elf) bytes"; \
	else \
		echo "[vinext-os] RISC-V 64 entry ready (riscv64-linux-gnu-gcc absent; skipping link)"; \
	fi
	@touch $@

clean:
	rm -rf $(OUT)
