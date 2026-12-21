CLANG ?= clang
HOST_CC ?= cc
LLD_LINK ?= lld-link
LD_LLD ?= ld.lld
LLVM_OBJCOPY ?= llvm-objcopy
BUILD_DIR := build
EFI_BOOT_DIR := $(BUILD_DIR)/esp/EFI/BOOT
EFI_APP := $(EFI_BOOT_DIR)/BOOTX64.EFI
KERNEL_ELF := $(BUILD_DIR)/kernel.elf
KERNEL_BIN := $(BUILD_DIR)/KERNEL.BIN
KERNEL_OBJ := $(BUILD_DIR)/kernel.o
KERNEL_ENTRY_OBJ := $(BUILD_DIR)/kernel-entry.o
KERNEL_ISR_OBJ := $(BUILD_DIR)/kernel-interrupts.o
KERNEL_DEVICES_OBJ := $(BUILD_DIR)/kernel-devices.o
KERNEL_AHCI_OBJ := $(BUILD_DIR)/ahci.o
KERNEL_FAT_OBJ := $(BUILD_DIR)/fat16.o
KERNEL_NET_OBJ := $(BUILD_DIR)/net.o
DISK_IMAGE := $(BUILD_DIR)/ZXFusion.img
APP_HELLO := $(BUILD_DIR)/HELLO.ELF
APP_BASIC := $(BUILD_DIR)/BASIC.ELF
APP_DRAW := $(BUILD_DIR)/DRAW.ELF
APP_ZXFM := $(BUILD_DIR)/ZXFM.ELF
APP_PROTECT := $(BUILD_DIR)/PROTECT.ELF
APP_PROCESS_DEMO := $(BUILD_DIR)/PROCS.ELF
APP_SSHD := $(BUILD_DIR)/SSHD.ELF
APP_ZX48 := $(BUILD_DIR)/ZX48.ELF
ZX48_LOG_OBJ := $(BUILD_DIR)/zx48-log-user.o
USER_RUNTIME_OBJ := $(BUILD_DIR)/user-runtime.o
USER_SYSCALL_OBJ := $(BUILD_DIR)/user-syscall.o
USER_SHA256_OBJ := $(BUILD_DIR)/sha256-user.o
USER_DRBG_OBJ := $(BUILD_DIR)/hmac-drbg-user.o
USER_SSH_PACKET_OBJ := $(BUILD_DIR)/ssh-packet-user.o
USER_SSH_TRANSPORT_OBJ := $(BUILD_DIR)/ssh-transport-user.o
USER_X25519_OBJ := $(BUILD_DIR)/x25519-user.o
USER_SSH_KEX_OBJ := $(BUILD_DIR)/ssh-kex-user.o
USER_AES_OBJ := $(BUILD_DIR)/aes128-user.o
USER_SHA512_OBJ := $(BUILD_DIR)/sha512-user.o
USER_ED25519_OBJ := $(BUILD_DIR)/ed25519-user.o
USER_CHACHAPOLY_OBJ := $(BUILD_DIR)/ssh-chachapoly-user.o

.PHONY: all image run crypto test-crypto test-sshd test-basic-numeric test-basic-snake test-basic-space test-zx48-interrupts test-z80-reference fpu-context-app clean

all: image

image: crypto $(EFI_APP) $(KERNEL_BIN) $(APP_HELLO) $(APP_BASIC) $(APP_DRAW) $(APP_ZXFM) $(APP_PROTECT) $(APP_PROCESS_DEMO) $(APP_SSHD) $(APP_ZX48)
	python3 scripts/make-z80-demo.py
	./scripts/build-image.sh

# Build the freestanding SSH crypto and transport components for user-space apps.
crypto: $(USER_SHA256_OBJ) $(USER_SHA512_OBJ) $(USER_ED25519_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ)

test-crypto:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/crypto-ssh-kex.c src/user/crypto/ssh_kex.c \
		src/user/crypto/x25519.c src/user/crypto/sha256.c \
		src/user/crypto/hmac_drbg.c -o $(BUILD_DIR)/test-crypto-ssh-kex
	$(BUILD_DIR)/test-crypto-ssh-kex
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/crypto-ssh-packet.c src/user/crypto/aes128.c \
		src/user/crypto/ssh_packet.c src/user/crypto/hmac_drbg.c \
		src/user/crypto/sha256.c src/user/crypto/sha512.c \
		-o $(BUILD_DIR)/test-crypto-ssh-packet
	$(BUILD_DIR)/test-crypto-ssh-packet
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/crypto-sha512.c src/user/crypto/sha512.c -o $(BUILD_DIR)/test-sha512
	$(BUILD_DIR)/test-sha512
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/crypto-ed25519.c src/user/crypto/ed25519.c \
		src/user/crypto/sha512.c -o $(BUILD_DIR)/test-ed25519
	$(BUILD_DIR)/test-ed25519
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/ssh-transport.c src/user/crypto/aes128.c \
		src/user/crypto/ssh_transport.c \
		src/user/crypto/ssh_packet.c src/user/crypto/hmac_drbg.c \
		src/user/crypto/sha256.c src/user/crypto/sha512.c \
		-o $(BUILD_DIR)/test-ssh-transport
	$(BUILD_DIR)/test-ssh-transport
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/crypto-ssh-chachapoly.c src/user/crypto/ssh_chachapoly.c \
		src/user/crypto/hmac_drbg.c src/user/crypto/sha256.c \
		-o $(BUILD_DIR)/test-crypto-ssh-chachapoly
	$(BUILD_DIR)/test-crypto-ssh-chachapoly

test-sshd:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror \
		-Isrc/user/include -Isrc/user/crypto tests/sshd-protocol.c \
		src/user/sshd.c src/user/crypto/aes128.c \
		src/user/crypto/ssh_transport.c \
		src/user/crypto/ssh_kex.c src/user/crypto/x25519.c \
		src/user/crypto/ssh_packet.c src/user/crypto/hmac_drbg.c \
		src/user/crypto/sha256.c src/user/crypto/ed25519.c \
		src/user/crypto/sha512.c src/user/crypto/ssh_chachapoly.c \
		-o $(BUILD_DIR)/test-sshd-protocol
	$(BUILD_DIR)/test-sshd-protocol

.PHONY: test-zx48-tap-stream
test-zx48-tap-stream:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
		-Isrc/user -Isrc/user/include tests/zx48-tap-stream.c \
		src/user/zx48_tap.c src/user/zx48_tap_stream.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/test-zx48-tap-stream
	$(BUILD_DIR)/test-zx48-tap-stream

test-zx48-interrupts:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/zx48-interrupts.c src/user/z80/z80.c src/user/zx48_z80.c \
		-o $(BUILD_DIR)/test-zx48-interrupts
	$(BUILD_DIR)/test-zx48-interrupts

test-z80-reference:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/z80test-runner.c src/user/z80/z80.c \
		-o $(BUILD_DIR)/z80test-runner
	$(BUILD_DIR)/z80test-runner \
		tests/fixtures/z80test/z80doc.tap \
		tests/fixtures/z80test/z80docflags.tap

test-basic-numeric:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections \
		-fdata-sections -Isrc/user/include tests/basic-numeric.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/test-basic-numeric
	$(BUILD_DIR)/test-basic-numeric

# Requires the original external tape at vdisk/SNAKE10.TAP (see TAP_SOURCES.TXT).
test-basic-snake:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections \
		-fdata-sections -Isrc/user/include tests/basic-snake.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/test-basic-snake
	$(BUILD_DIR)/test-basic-snake

# Requires the original external tape at vdisk/SPACE10.TAP (see TAP_SOURCES.TXT).
test-basic-space:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections \
		-fdata-sections -Isrc/user/include tests/basic-space.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/test-basic-space
	$(BUILD_DIR)/test-basic-space

# Run this optional diagnostic ELF inside the guest, alongside SSHD.
fpu-context-app:
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c tests/fpu-context.S -o $(BUILD_DIR)/fpu-context.o
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $(BUILD_DIR)/FPUTEST.ELF $(BUILD_DIR)/fpu-context.o

$(BUILD_DIR)/uefi.obj: src/boot/uefi.c src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-pc-win32-coff -O2 -Wall -Wextra -Werror \
		-ffreestanding -fshort-wchar -fno-stack-protector -fno-builtin \
		-mno-red-zone -c $< -o $@

$(KERNEL_OBJ): src/kernel/kernel.c src/kernel/memory.h src/kernel/elf64.h src/kernel/ahci.h src/kernel/fat16.h src/kernel/vfs.h src/kernel/net.h src/boot/bootinfo.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/memory.o: src/kernel/memory.c src/kernel/memory.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/elf64.o: src/kernel/elf64.c src/kernel/elf64.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/hello-user.o: src/user/hello.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/basic-user.o: src/user/basic.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/draw-user.o: src/user/draw.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zxfm-user.o: src/user/zxfm.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/protect-user.o: src/user/protect.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/process-demo-user.o: src/user/process_demo.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(USER_RUNTIME_OBJ): src/user/runtime.S
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(USER_SYSCALL_OBJ): src/user/syscall.S src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(USER_SHA256_OBJ): src/user/crypto/sha256.c src/user/crypto/sha256.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SHA512_OBJ): src/user/crypto/sha512.c src/user/crypto/sha512.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_ED25519_OBJ): src/user/crypto/ed25519.c src/user/crypto/ed25519.h src/user/crypto/sha512.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_CHACHAPOLY_OBJ): src/user/crypto/ssh_chachapoly.c src/user/crypto/ssh_chachapoly.h src/user/crypto/ssh_packet.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_DRBG_OBJ): src/user/crypto/hmac_drbg.c src/user/crypto/hmac_drbg.h src/user/crypto/sha256.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -Isrc/user/include -c $< -o $@

$(USER_AES_OBJ): src/user/crypto/aes128.c src/user/crypto/aes128.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_PACKET_OBJ): src/user/crypto/ssh_packet.c src/user/crypto/ssh_packet.h src/user/crypto/aes128.h src/user/crypto/hmac_drbg.h src/user/crypto/sha256.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_TRANSPORT_OBJ): src/user/crypto/ssh_transport.c src/user/crypto/ssh_transport.h src/user/crypto/ssh_packet.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_X25519_OBJ): src/user/crypto/x25519.c src/user/crypto/x25519.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_KEX_OBJ): src/user/crypto/ssh_kex.c src/user/crypto/ssh_kex.h src/user/crypto/x25519.h src/user/crypto/sha256.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -Isrc/user/include -c $< -o $@

$(APP_HELLO): $(BUILD_DIR)/hello-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/hello-user.o

$(BUILD_DIR)/spectrum-input-user.o: src/user/spectrum_input.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(APP_BASIC): $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/spectrum-input-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/spectrum-input-user.o

$(APP_DRAW): $(BUILD_DIR)/draw-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/draw-user.o

$(APP_ZXFM): $(BUILD_DIR)/zxfm-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/zxfm-user.o

$(APP_PROTECT): $(BUILD_DIR)/protect-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/protect-user.o

$(APP_PROCESS_DEMO): $(BUILD_DIR)/process-demo-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/process-demo-user.o

$(BUILD_DIR)/zx48-user.o: src/user/zx48.c src/user/zx48_tap_stream.h src/user/z80/z80.h src/user/zx48_timing.h src/user/zx48_tap.h src/user/zx48_pulse.h src/user/zx48_tzx.h src/user/zx48_z80.h src/user/zx48_log.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(ZX48_LOG_OBJ): src/user/zx48_log.c src/user/zx48_log.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zx48-tap-user.o: src/user/zx48_tap.c src/user/zx48_tap.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/zx48-tap-stream-user.o: src/user/zx48_tap_stream.c src/user/zx48_tap_stream.h src/user/zx48_tap.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zx48-pulse-user.o: src/user/zx48_pulse.c src/user/zx48_pulse.h src/user/zx48_tap.h src/user/zx48_tzx.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/zx48-tzx-user.o: src/user/zx48_tzx.c src/user/zx48_tzx.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/zx48-z80-user.o: src/user/zx48_z80.c src/user/zx48_z80.h src/user/z80/z80.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/z80-core-user.o: src/user/z80/z80.c src/user/z80/z80.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -std=c99 -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -DZX_FREESTANDING -c $< -o $@

$(APP_ZX48): $(ZX48_LOG_OBJ) $(BUILD_DIR)/zx48-user.o $(BUILD_DIR)/zx48-tap-user.o $(BUILD_DIR)/zx48-tap-stream-user.o $(BUILD_DIR)/zx48-tzx-user.o $(BUILD_DIR)/zx48-pulse-user.o $(BUILD_DIR)/zx48-z80-user.o $(BUILD_DIR)/spectrum-input-user.o $(BUILD_DIR)/z80-core-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(ZX48_LOG_OBJ) $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/zx48-user.o $(BUILD_DIR)/zx48-tap-user.o $(BUILD_DIR)/zx48-tap-stream-user.o $(BUILD_DIR)/zx48-tzx-user.o $(BUILD_DIR)/zx48-pulse-user.o $(BUILD_DIR)/zx48-z80-user.o $(BUILD_DIR)/spectrum-input-user.o $(BUILD_DIR)/z80-core-user.o

$(BUILD_DIR)/sshd-user.o: src/user/sshd.c src/user/include/zxos.h src/abi/syscall.h src/user/crypto/ssh_chachapoly.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(APP_SSHD): $(BUILD_DIR)/sshd-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(USER_SHA256_OBJ) $(USER_SHA512_OBJ) $(USER_ED25519_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(USER_SHA256_OBJ) $(USER_SHA512_OBJ) $(USER_ED25519_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ) $(BUILD_DIR)/sshd-user.o

$(KERNEL_ENTRY_OBJ): src/kernel/entry.S
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(KERNEL_ISR_OBJ): src/kernel/interrupts.S
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(KERNEL_DEVICES_OBJ): src/kernel/devices.c src/kernel/interrupts.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_AHCI_OBJ): src/kernel/ahci.c src/kernel/ahci.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_FAT_OBJ): src/kernel/fat16.c src/kernel/fat16.h src/kernel/ahci.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_NET_OBJ): src/kernel/net.c src/kernel/net.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_BIN): $(KERNEL_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_FAT_OBJ) $(BUILD_DIR)/vfs.o $(KERNEL_NET_OBJ) src/kernel/kernel.ld
	$(LD_LLD) -T src/kernel/kernel.ld -nostdlib -o $(KERNEL_ELF) \
		$(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_FAT_OBJ) $(BUILD_DIR)/vfs.o $(KERNEL_NET_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(KERNEL_OBJ)
	$(LLVM_OBJCOPY) -O binary $(KERNEL_ELF) $@

$(EFI_APP): $(BUILD_DIR)/uefi.obj
	@mkdir -p $(EFI_BOOT_DIR)
	$(LLD_LINK) /subsystem:efi_application /entry:efi_main /nodefaultlib \
		/machine:x64 /out:$@ $<

run: image
	./scripts/run-qemu.sh $(DISK_IMAGE)

clean:
	rm -f $(ZX48_LOG_OBJ) $(BUILD_DIR)/vfs.o
	rm -f $(BUILD_DIR)/uefi.obj $(KERNEL_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(BUILD_DIR)/hello-user.o $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/spectrum-input-user.o $(BUILD_DIR)/draw-user.o $(BUILD_DIR)/mc-user.o $(BUILD_DIR)/MC.ELF $(BUILD_DIR)/zxfm-user.o $(BUILD_DIR)/protect-user.o $(BUILD_DIR)/process-demo-user.o $(BUILD_DIR)/sshd-user.o $(BUILD_DIR)/zx48-user.o $(BUILD_DIR)/zx48-tap-user.o $(BUILD_DIR)/zx48-tap-stream-user.o $(BUILD_DIR)/zx48-tzx-user.o $(BUILD_DIR)/zx48-pulse-user.o $(BUILD_DIR)/zx48-z80-user.o $(BUILD_DIR)/z80-core-user.o $(APP_HELLO) $(APP_BASIC) $(APP_DRAW) $(APP_ZXFM) $(APP_PROTECT) $(APP_PROCESS_DEMO) $(APP_SSHD) $(APP_ZX48) $(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_FAT_OBJ) \
		$(KERNEL_ELF) $(KERNEL_BIN) $(EFI_APP) $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(USER_SHA256_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ) $(KERNEL_NET_OBJ)

$(BUILD_DIR)/vfs.o: src/kernel/vfs.c src/kernel/vfs.h src/kernel/fat16.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/file-io-user.o: src/user/file_io.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

.PHONY: test-vfs-storage
test-vfs-storage:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tests/vfs-storage.c src/kernel/vfs.c src/kernel/fat16.c -o $(BUILD_DIR)/test-vfs-storage
	bash scripts/test-vfs-storage.sh $(BUILD_DIR)/test-vfs-storage

.PHONY: file-io-app
file-io-app: $(BUILD_DIR)/FDTEST.ELF
$(BUILD_DIR)/fdtest-user.o: tests/file-io-app.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user/include -c $< -o $@
$(BUILD_DIR)/FDTEST.ELF: $(BUILD_DIR)/fdtest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/fdtest-user.o
