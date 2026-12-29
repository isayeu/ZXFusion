CLANG ?= clang
HOST_CC ?= cc
LLD_LINK ?= lld-link
LD_LLD ?= ld.lld
LLVM_OBJCOPY ?= llvm-objcopy
BUILD_DIR := build
CORPUS_DIR ?= external
EFI_BOOT_DIR := $(BUILD_DIR)/esp/EFI/BOOT
EFI_APP := $(EFI_BOOT_DIR)/BOOTX64.EFI
KERNEL_ELF := $(BUILD_DIR)/kernel.elf
KERNEL_BIN := $(BUILD_DIR)/KERNEL.BIN
KERNEL_OBJ := $(BUILD_DIR)/kernel.o
KERNEL_ENTRY_OBJ := $(BUILD_DIR)/kernel-entry.o
KERNEL_ISR_OBJ := $(BUILD_DIR)/kernel-interrupts.o
KERNEL_DEVICES_OBJ := $(BUILD_DIR)/kernel-devices.o
KERNEL_AHCI_OBJ := $(BUILD_DIR)/ahci.o
KERNEL_AC97_OBJ := $(BUILD_DIR)/ac97.o
KERNEL_FAT_OBJ := $(BUILD_DIR)/fat16.o
KERNEL_UNICODE_OBJ := $(BUILD_DIR)/unicode-fold.o
KERNEL_NET_OBJ := $(BUILD_DIR)/net.o
KERNEL_ACPI_OBJ := $(BUILD_DIR)/acpi.o
KERNEL_TTY_OBJ := $(BUILD_DIR)/tty.o
KERNEL_VARIANT_COUNT := 31
# Variant 31 would place the kernel BSS 0xC0 bytes into the fixed scheduler
# stack at 0x7e0000.  Keep the highest safe KASLR base; the VM tests only need
# multiple independent bases, not an image that overlaps its interrupt stack.
KERNEL_VARIANT_INDICES := $(shell seq 1 30)
KERNEL_VARIANT_BINS := $(addprefix $(BUILD_DIR)/KERNEL,$(addsuffix .BIN,$(KERNEL_VARIANT_INDICES)))
KERNEL_VARIANT_ELFS := $(addprefix $(BUILD_DIR)/kernel,$(addsuffix .elf,$(KERNEL_VARIANT_INDICES)))
KERNEL_OBJECTS := $(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_AC97_OBJ) $(KERNEL_ACPI_OBJ) $(KERNEL_TTY_OBJ) $(KERNEL_FAT_OBJ) $(KERNEL_UNICODE_OBJ) $(BUILD_DIR)/vfs.o $(KERNEL_NET_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(KERNEL_OBJ)
DISK_IMAGE := $(BUILD_DIR)/ZXFusion.img
APP_HELLO := $(BUILD_DIR)/HELLO.ELF
APP_BASIC := $(BUILD_DIR)/BASIC.ELF
APP_DRAW := $(BUILD_DIR)/DRAW.ELF
APP_ZXFM := $(BUILD_DIR)/ZXFM.ELF
APP_PROTECT := $(BUILD_DIR)/PROTECT.ELF
APP_PROCESS_DEMO := $(BUILD_DIR)/PROCS.ELF
APP_SSHD := $(BUILD_DIR)/SSHD.ELF
APP_USHELL := $(BUILD_DIR)/USHELL.ELF
APP_ZX48 := $(BUILD_DIR)/ZX48.ELF
APP_PLAYWAV := $(BUILD_DIR)/PLAYWAV.ELF
APP_ARGS := $(BUILD_DIR)/ARGS.ELF
APP_SLOTS := $(BUILD_DIR)/SLOTS.ELF
APP_WAITTEST := $(BUILD_DIR)/WAITTEST.ELF
APP_PRIOTEST := $(BUILD_DIR)/PRIOTEST.ELF
APP_PTYTEST := $(BUILD_DIR)/PTYTEST.ELF
APP_HEAPTEST := $(BUILD_DIR)/HEAPTEST.ELF
APP_IPCTEST := $(BUILD_DIR)/IPCTEST.ELF
APP_PIPETEST := $(BUILD_DIR)/PIPETEST.ELF
APP_SHMTEST := $(BUILD_DIR)/SHMTEST.ELF
APP_CAPTEST := $(BUILD_DIR)/CAPTEST.ELF
APP_RTTEST := $(BUILD_DIR)/RTTEST.ELF
APP_XFRTEST := $(BUILD_DIR)/XFRTEST.ELF
APP_AUDTEST := $(BUILD_DIR)/AUDTEST.ELF
APP_ASLRTEST := $(BUILD_DIR)/ASLRTEST.ELF
APP_SSPTEST := $(BUILD_DIR)/SSPTEST.ELF
OGG_TREMOR_SRCS := block.c codebook.c floor0.c floor1.c info.c mapping0.c \
	mdct.c registry.c res012.c sharedbook.c synthesis.c window.c vorbisfile.c
OGG_LIBOGG_SRCS := bitwise.c framing.c
OGG_TREMOR_OBJS := $(patsubst %.c,$(BUILD_DIR)/ogg-%-user.o,$(OGG_TREMOR_SRCS))
OGG_LIBOGG_OBJS := $(patsubst %.c,$(BUILD_DIR)/ogg-libogg-%-user.o,$(OGG_LIBOGG_SRCS))
OGG_OBJS := $(OGG_TREMOR_OBJS) $(OGG_LIBOGG_OBJS) \
	$(BUILD_DIR)/ogg-runtime-user.o $(BUILD_DIR)/ogg-decode-user.o
HOST_OGG_SRCS := $(addprefix src/user/ogg/,$(OGG_TREMOR_SRCS)) \
	$(addprefix src/user/ogg/libogg/src/,$(OGG_LIBOGG_SRCS))
ZX48_LOG_OBJ := $(BUILD_DIR)/zx48-log-user.o
ZX48_FDC_OBJ := $(BUILD_DIR)/zx48-fdc-user.o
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
USER_AESGCM_OBJ := $(BUILD_DIR)/aes-gcm-user.o
USER_SSH_AESGCM_OBJ := $(BUILD_DIR)/ssh-aesgcm-user.o

.PHONY: all image run crypto test-crypto test-sshd test-basic-numeric test-basic-snake test-basic-space test-zx48-interrupts test-zx48-timing test-zx48-plus3 test-zx48-fdc test-zx48-floating-bus test-z80-reference test-z80-memory-wait test-z80-block-repeat-wait test-z80-io-wait test-fat16-app-read test-fat16-lfn-fold test-ay-mixer test-ay-stream test-beeper-mixer test-zx48-audio test-stc-player fpu-context-app clean

all: image

image: crypto $(EFI_APP) $(KERNEL_BIN) $(KERNEL_VARIANT_BINS) $(APP_HELLO) $(APP_BASIC) $(APP_DRAW) $(APP_ZXFM) $(APP_PROTECT) $(APP_PROCESS_DEMO) $(APP_SSHD) $(APP_USHELL) $(APP_ZX48) $(APP_PLAYWAV) $(APP_ARGS) $(APP_SLOTS) $(APP_WAITTEST) $(APP_PRIOTEST) $(APP_PTYTEST) $(APP_HEAPTEST) $(APP_IPCTEST) $(APP_PIPETEST) $(APP_SHMTEST) $(APP_CAPTEST) $(APP_RTTEST) $(APP_XFRTEST) $(APP_AUDTEST) $(APP_ASLRTEST) $(APP_SSPTEST)
	python3 scripts/make-z80-demo.py
	python3 scripts/make-zx48-plus3-demo.py
	python3 scripts/make-zx48-16k-demo.py
	./scripts/build-image.sh

# Build the freestanding SSH crypto and transport components for user-space apps.
crypto: $(USER_SHA256_OBJ) $(USER_SHA512_OBJ) $(USER_ED25519_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_AESGCM_OBJ) $(USER_SSH_AESGCM_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ)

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
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/crypto \
		tests/crypto-ssh-aesgcm.c src/user/crypto/ssh_aesgcm.c \
		src/user/crypto/aes_gcm.c src/user/crypto/aes128.c \
		src/user/crypto/hmac_drbg.c src/user/crypto/sha256.c \
		-o $(BUILD_DIR)/test-crypto-ssh-aesgcm
	$(BUILD_DIR)/test-crypto-ssh-aesgcm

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
		src/user/crypto/aes_gcm.c src/user/crypto/ssh_aesgcm.c \
		-o $(BUILD_DIR)/test-sshd-protocol
	$(BUILD_DIR)/test-sshd-protocol

test-ay-mixer:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/ay-mixer.c src/user/ay_mixer.c -o $(BUILD_DIR)/test-ay-mixer
	$(BUILD_DIR)/test-ay-mixer

.PHONY: test-playwav
test-playwav:
	mkdir -p $(BUILD_DIR)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/include tests/playwav.c -lm -o $(BUILD_DIR)/test-playwav
	$(BUILD_DIR)/test-playwav

.PHONY: test-stc-player
test-stc-player:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/stc-player.c src/user/stc_player.c -o $(BUILD_DIR)/test-stc-player
	$(BUILD_DIR)/test-stc-player

test-ay-stream:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/ay-stream.c src/user/ay_stream.c src/user/pcm_sink.c \
		src/user/ay_mixer.c -o $(BUILD_DIR)/test-ay-stream
	$(BUILD_DIR)/test-ay-stream

test-beeper-mixer:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/beeper-mixer.c src/user/beeper_mixer.c \
		-o $(BUILD_DIR)/test-beeper-mixer
	$(BUILD_DIR)/test-beeper-mixer

test-zx48-audio:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
		-Isrc/user -Isrc/user/include tests/zx48-audio.c \
		src/user/ay_mixer.c src/user/beeper_mixer.c src/user/pcm_sink.c \
		src/user/z80/z80.c src/user/zx48_fdc.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/test-zx48-audio
	$(BUILD_DIR)/test-zx48-audio

test-fat16-lfn-fold:
	@mkdir -p $(BUILD_DIR)
	python3 scripts/gen-unicode-fold.py $(BUILD_DIR)/unicode-fold.c
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/kernel -Isrc/abi \
		tests/fat16-lfn-fold.c $(BUILD_DIR)/unicode-fold.c -o $(BUILD_DIR)/test-fat16-lfn-fold
	$(BUILD_DIR)/test-fat16-lfn-fold

test-z80-io-wait:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/z80-io-wait.c src/user/z80/z80.c -o $(BUILD_DIR)/test-z80-io-wait
	$(BUILD_DIR)/test-z80-io-wait

.PHONY: test-zx48-tap-stream
test-zx48-tap-stream:
	@if [ ! -f "$(CORPUS_DIR)/vdisk/48.ROM" ] || \
	    [ ! -f "$(CORPUS_DIR)/vdisk/128.ROM" ] || \
	    [ ! -f "$(CORPUS_DIR)/vdisk/PLUS2.ROM" ] || \
	    [ ! -f "$(CORPUS_DIR)/vdisk/PLUS3.ROM" ]; then \
		echo "SKIP: optional ZX48 ROMs are missing from $(CORPUS_DIR)/vdisk"; \
	else \
		mkdir -p $(BUILD_DIR); \
		$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
			-Isrc/user -Isrc/user/include tests/zx48-tap-stream.c \
			src/user/zx48_tap.c src/user/zx48_tap_stream.c -Wl,--gc-sections \
			-o $(BUILD_DIR)/test-zx48-tap-stream; \
		ZXFUSION_CORPUS_DIR="$(CORPUS_DIR)" $(BUILD_DIR)/test-zx48-tap-stream; \
	fi

.PHONY: test-zx48-pulse
test-zx48-pulse:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/zx48-pulse.c src/user/zx48_pulse.c src/user/zx48_tzx.c \
		src/user/zx48_tap.c -o $(BUILD_DIR)/test-zx48-pulse
	$(BUILD_DIR)/test-zx48-pulse

.PHONY: test-zx48-pulse-rom
test-zx48-pulse-rom:
	@if [ ! -f "$(CORPUS_DIR)/vdisk/48.ROM" ]; then \
		echo "SKIP: optional 48.ROM is missing from $(CORPUS_DIR)/vdisk"; \
	else \
		mkdir -p $(BUILD_DIR); \
		$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
			-Isrc/user -Isrc/user/include tests/zx48-pulse-rom.c \
			src/user/z80/z80.c src/user/zx48_pulse.c src/user/zx48_tzx.c \
			src/user/zx48_tap.c src/user/ay_mixer.c src/user/zx48_fdc.c \
			-Wl,--gc-sections \
			-o $(BUILD_DIR)/test-zx48-pulse-rom; \
		ZXFUSION_CORPUS_DIR="$(CORPUS_DIR)" $(BUILD_DIR)/test-zx48-pulse-rom; \
	fi

test-zx48-interrupts:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/zx48-interrupts.c src/user/z80/z80.c src/user/zx48_z80.c \
		-o $(BUILD_DIR)/test-zx48-interrupts
	$(BUILD_DIR)/test-zx48-interrupts

test-zx48-timing:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/zx48-timing.c -o $(BUILD_DIR)/test-zx48-timing
	$(BUILD_DIR)/test-zx48-timing

.PHONY: test-zx48-raster-vm-plus3
test-zx48-raster-vm-plus3: image
	python3 scripts/test-zx48-raster-vm.py rasterplus3

test-zx48-plus3:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror \
		tests/zx48-plus3.c -o $(BUILD_DIR)/test-zx48-plus3
	$(BUILD_DIR)/test-zx48-plus3

test-zx48-fdc:
	@if [ ! -f "$(CORPUS_DIR)/plus3/HELLO.DSK" ]; then \
		echo "SKIP: optional +3 test disk is missing from $(CORPUS_DIR)/plus3"; \
	else \
		mkdir -p $(BUILD_DIR); \
		$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
			tests/zx48-fdc.c src/user/zx48_fdc.c -o $(BUILD_DIR)/test-zx48-fdc; \
		$(BUILD_DIR)/test-zx48-fdc "$(CORPUS_DIR)/plus3/HELLO.DSK"; \
	fi

test-zx48-floating-bus:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
		-Isrc/user -Isrc/user/include tests/zx48-floating-bus.c \
		src/user/spectrum_input.c src/user/ay_mixer.c src/user/zx48_fdc.c \
		-Wl,--gc-sections \
		-o $(BUILD_DIR)/test-zx48-floating-bus
	$(BUILD_DIR)/test-zx48-floating-bus

test-z80-reference:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/z80test-runner.c src/user/z80/z80.c \
		-o $(BUILD_DIR)/z80test-runner
	$(BUILD_DIR)/z80test-runner \
		tests/fixtures/z80test/z80doc.tap \
		tests/fixtures/z80test/z80docflags.tap \
		tests/fixtures/z80test/z80flags.tap \
		tests/fixtures/z80test/z80full.tap \
		tests/fixtures/z80test/z80ccf.tap \
		 tests/fixtures/z80test/z80memptr.tap

.PHONY: test-z80-memory-wait
test-z80-memory-wait:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/z80-memory-wait.c src/user/z80/z80.c \
		-o $(BUILD_DIR)/test-z80-memory-wait
	$(BUILD_DIR)/test-z80-memory-wait

.PHONY: test-z80-internal-wait
test-z80-internal-wait:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/z80-internal-wait.c src/user/z80/z80.c \
		-o $(BUILD_DIR)/test-z80-internal-wait
	$(BUILD_DIR)/test-z80-internal-wait

test-z80-block-repeat-wait:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user \
		tests/z80-block-repeat-wait.c src/user/z80/z80.c \
		-o $(BUILD_DIR)/test-z80-block-repeat-wait
	$(BUILD_DIR)/test-z80-block-repeat-wait

test-fat16-app-read:
	@mkdir -p $(BUILD_DIR)
	python3 scripts/gen-unicode-fold.py $(BUILD_DIR)/unicode-fold.c
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/kernel -Isrc/abi \
		tests/fat16-app-read.c src/kernel/vfs.c src/kernel/fat16.c $(BUILD_DIR)/unicode-fold.c \
		-o $(BUILD_DIR)/test-fat16-app-read
	$(BUILD_DIR)/test-fat16-app-read $(BUILD_DIR)/ZXFusion.img

test-basic-numeric:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections \
		-fdata-sections -Isrc/user/include tests/basic-numeric.c \
		src/user/zx48_fp.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/test-basic-numeric
	ZX_BASIC_MATH_TRACE=$(BUILD_DIR)/basic-math-steps.trace \
		$(BUILD_DIR)/test-basic-numeric
	python3 scripts/validate-basic-math-steps.py \
		$(BUILD_DIR)/basic-math-steps.trace
	@if [ -f /tmp/zx48.math ]; then \
		python3 scripts/compare-zx48-math-trace.py /tmp/zx48.math \
			tests/data/zx48-math-oracle.trace; \
	else \
		python3 scripts/compare-zx48-math-trace.py \
			tests/data/zx48-math-oracle.trace \
			tests/data/zx48-math-oracle.trace >/dev/null; \
		echo "ZX48 math oracle fixture validated (run QEMU oracle to compare a fresh trace)"; \
	fi
	python3 scripts/decode-zx48-rom-coefficients.py external/vdisk/48.ROM \
		-o $(BUILD_DIR)/zx48-rom-coefficients.generated.json
	cmp $(BUILD_DIR)/zx48-rom-coefficients.generated.json \
		tests/data/zx48-rom-coefficients.json

.PHONY: test-zx48-fp
test-zx48-fp:
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/include \
		tests/zx48-fp.c src/user/zx48_fp.c -o $(BUILD_DIR)/test-zx48-fp
	$(BUILD_DIR)/test-zx48-fp

$(BUILD_DIR)/test-zx48-fp-runner: tests/zx48-fp-runner.c src/user/zx48_fp.c src/user/include/zx48_fp.h
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user/include \
		tests/zx48-fp-runner.c src/user/zx48_fp.c -o $@

.PHONY: test-zx48-fp-snapshots
test-zx48-fp-snapshots: test-zx48-fp $(BUILD_DIR)/test-zx48-fp-runner
	python3 scripts/verify-zx48-fp-snapshots.py \
		build/rom-math/autooracle $(BUILD_DIR)/test-zx48-fp-runner

.PHONY: test-zx48-fp-rom
test-zx48-fp-rom: image $(BUILD_DIR)/test-zx48-fp-runner
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation ADD
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation MUL
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV --fp-case I5
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV --fp-case F5
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV --fp-case F6
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV --fp-case F7
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV --fp-case F8 --settle-seconds 8
	python3 scripts/run-zx48-rom-math-oracle-vm.py --fp-operation DIV --fp-case F10 --settle-seconds 8
	python3 scripts/verify-zx48-fp-snapshots.py \
		build/rom-math/autooracle $(BUILD_DIR)/test-zx48-fp-runner \
		--arithmetic-only --require-div-branches

.PHONY: test-zx48-dec-to-fp-rom
test-zx48-dec-to-fp-rom: image
	python3 scripts/run-zx48-rom-math-oracle-vm.py --dec-to-fp --settle-seconds 20
	cmp build/rom-math/autooracle/zx48-dec-to-fp-rom.txt tests/data/zx48-dec-to-fp-rom.txt

.PHONY: test-basic-math-alignment
test-basic-math-alignment:
	@mkdir -p $(BUILD_DIR)/rom-math
	python3 tests/test-zx48-math-aligner.py
	@for function in SIN COS TAN ATN LN EXP; do \
		lower=$$(printf '%s' $$function | tr '[:upper:]' '[:lower:]'); \
		trace=$(BUILD_DIR)/rom-math/autooracle/zx48-$$lower-deep.trace; \
		if [ ! -f "$$trace" ]; then trace=tests/data/zx48-$$lower-oracle.trace; fi; \
		if [ -f "$$trace" ]; then \
			python3 scripts/align-zx48-common-vectors.py "$$trace" \
				--operation $$function \
				--output $(BUILD_DIR)/rom-math/$$lower-alignment.json; \
		else \
			python3 scripts/align-zx48-math-phases.py \
				$(BUILD_DIR)/basic-math-steps.trace "$$trace" \
				--operation $$function \
				--json $(BUILD_DIR)/rom-math/$$lower-alignment.json; \
		fi; \
	done
	@python3 -c 'import json,pathlib,sys; root=pathlib.Path(sys.argv[1]); names=("sin","cos","tan","atn","ln","exp"); reports=[json.loads((root/(name+"-alignment.json")).read_text())[name.upper()] for name in names]; bad=[(name,data["exact_monotonic_matches"],data["host_checkpoints"],data["status"]) for name,data in zip(names,reports) if data["status"]!="exact" or data["exact_monotonic_matches"]!=data["host_checkpoints"]]; print("all six ZX48 math traces match every host checkpoint" if not bad else f"incomplete ZX48 math alignment: {bad}"); raise SystemExit(bool(bad))' $(BUILD_DIR)/rom-math
	@echo "ROM/host phase alignment report written to $(BUILD_DIR)/rom-math/*-alignment.json"

.PHONY: test-zx48-math-deep
test-zx48-math-deep:
	python3 scripts/validate-zx48-deep-trace.py \
		$(BUILD_DIR)/rom-math/autooracle/zx48-sin-deep.trace

# Requires the optional external tape at $(CORPUS_DIR)/vdisk/SNAKE10.TAP.
test-basic-snake:
	@if [ ! -f "$(CORPUS_DIR)/vdisk/SNAKE10.TAP" ]; then \
		echo "SKIP: optional SNAKE10.TAP is missing from $(CORPUS_DIR)/vdisk"; \
	else \
		mkdir -p $(BUILD_DIR); \
		$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections \
			-fdata-sections -Isrc/user/include tests/basic-snake.c \
			src/user/zx48_fp.c \
			-Wl,--gc-sections -o $(BUILD_DIR)/test-basic-snake; \
		$(BUILD_DIR)/test-basic-snake "$(CORPUS_DIR)/vdisk/SNAKE10.TAP"; \
	fi

# Requires the optional external tape at $(CORPUS_DIR)/vdisk/SPACE10.TAP.
test-basic-space:
	@if [ ! -f "$(CORPUS_DIR)/vdisk/SPACE10.TAP" ]; then \
		echo "SKIP: optional SPACE10.TAP is missing from $(CORPUS_DIR)/vdisk"; \
	else \
		mkdir -p $(BUILD_DIR); \
		$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections \
			-fdata-sections -Isrc/user/include tests/basic-space.c \
			src/user/zx48_fp.c \
			-Wl,--gc-sections -o $(BUILD_DIR)/test-basic-space; \
		$(BUILD_DIR)/test-basic-space "$(CORPUS_DIR)/vdisk/SPACE10.TAP"; \
	fi

# Run this optional diagnostic ELF inside the guest, alongside SSHD.
fpu-context-app:
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c tests/fpu-context.S -o $(BUILD_DIR)/fpu-context.o
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $(BUILD_DIR)/FPUTEST.ELF $(BUILD_DIR)/fpu-context.o

.PHONY: test-tty-editor
test-tty-editor:
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror \
		tests/tty-editor.c src/kernel/tty.c -o $(BUILD_DIR)/test-tty-editor
	$(BUILD_DIR)/test-tty-editor

$(BUILD_DIR)/uefi.obj: src/boot/uefi.c src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-pc-win32-coff -O2 -Wall -Wextra -Werror \
		-ffreestanding -fshort-wchar -fno-stack-protector -fno-builtin \
		-mno-red-zone -c $< -o $@

$(KERNEL_OBJ): src/kernel/kernel.c src/kernel/memory.h src/kernel/elf64.h src/kernel/ahci.h src/kernel/acpi.h src/kernel/tty.h src/kernel/fat16.h src/kernel/vfs.h src/kernel/net.h src/boot/bootinfo.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-Isrc/kernel \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_TTY_OBJ): src/kernel/tty.c src/kernel/tty.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-Isrc/kernel \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/memory.o: src/kernel/memory.c src/kernel/memory.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/elf64.o: src/kernel/elf64.c src/kernel/elf64.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/hello-user.o: src/user/hello.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/basic-user.o: src/user/basic.c src/user/include/zxos.h src/abi/syscall.h src/user/ay_mixer.h src/user/include/zx48_fp.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zx48-fp-user.o: src/user/zx48_fp.c src/user/include/zx48_fp.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/draw-user.o: src/user/draw.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zxfm-user.o: src/user/zxfm.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/protect-user.o: src/user/protect.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/process-demo-user.o: src/user/process_demo.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/args-user.o: src/user/args.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/slots-user.o: src/user/slots.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/waittest-user.o: src/user/waittest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/priotest-user.o: src/user/priotest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/ptytest-user.o: src/user/ptytest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/ushell-user.o: src/user/ushell.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/heaptest-user.o: src/user/heaptest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/ipctest-user.o: src/user/ipctest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/pipetest-user.o: src/user/pipetest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/shmtst-user.o: src/user/shmtst.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/captest-user.o: src/user/captest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/rttest-user.o: src/user/rttest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/xfrtest-user.o: src/user/xfrtest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/audittest-user.o: src/user/audittest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/aslrtest-user.o: src/user/aslrtest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/ssptest-user.o: src/user/ssptest.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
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
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SHA512_OBJ): src/user/crypto/sha512.c src/user/crypto/sha512.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_ED25519_OBJ): src/user/crypto/ed25519.c src/user/crypto/ed25519.h src/user/crypto/sha512.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_CHACHAPOLY_OBJ): src/user/crypto/ssh_chachapoly.c src/user/crypto/ssh_chachapoly.h src/user/crypto/ssh_packet.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_DRBG_OBJ): src/user/crypto/hmac_drbg.c src/user/crypto/hmac_drbg.h src/user/crypto/sha256.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -Isrc/user/include -c $< -o $@

$(USER_AES_OBJ): src/user/crypto/aes128.c src/user/crypto/aes128.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_AESGCM_OBJ): src/user/crypto/aes_gcm.c src/user/crypto/aes_gcm.h src/user/crypto/aes128.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_AESGCM_OBJ): src/user/crypto/ssh_aesgcm.c src/user/crypto/ssh_aesgcm.h src/user/crypto/aes_gcm.h src/user/crypto/ssh_packet.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_PACKET_OBJ): src/user/crypto/ssh_packet.c src/user/crypto/ssh_packet.h src/user/crypto/aes128.h src/user/crypto/hmac_drbg.h src/user/crypto/sha256.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_TRANSPORT_OBJ): src/user/crypto/ssh_transport.c src/user/crypto/ssh_transport.h src/user/crypto/ssh_packet.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_X25519_OBJ): src/user/crypto/x25519.c src/user/crypto/x25519.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -c $< -o $@

$(USER_SSH_KEX_OBJ): src/user/crypto/ssh_kex.c src/user/crypto/ssh_kex.h src/user/crypto/x25519.h src/user/crypto/sha256.h src/user/crypto/hmac_drbg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/crypto -Isrc/user/include -c $< -o $@

$(APP_HELLO): $(BUILD_DIR)/hello-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/hello-user.o

$(BUILD_DIR)/spectrum-input-user.o: src/user/spectrum_input.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(APP_BASIC): $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/zx48-fp-user.o $(BUILD_DIR)/ay-mixer-user.o $(BUILD_DIR)/spectrum-input-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/zx48-fp-user.o $(BUILD_DIR)/ay-mixer-user.o $(BUILD_DIR)/spectrum-input-user.o

$(APP_DRAW): $(BUILD_DIR)/draw-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/draw-user.o

$(APP_ZXFM): $(BUILD_DIR)/zxfm-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/zxfm-user.o

$(BUILD_DIR)/playwav-user.o: src/user/playwav.c src/user/include/zxos.h src/abi/syscall.h src/user/ogg/ogg_decode.h src/user/stc_player.h src/user/ay_mixer.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/ogg-%-user.o: src/user/ogg/%.c src/user/ogg/libogg/include/ogg/ogg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -w \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -DHAVE_ALLOCA_H \
		-Isrc/user/ogg/compat -Isrc/user/ogg/libogg/include -Isrc/user/ogg \
		-c $< -o $@

$(BUILD_DIR)/ogg-libogg-%-user.o: src/user/ogg/libogg/src/%.c src/user/ogg/libogg/include/ogg/ogg.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -w \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -DHAVE_ALLOCA_H \
		-Isrc/user/ogg/compat -Isrc/user/ogg/libogg/include -Isrc/user/ogg \
		-c $< -o $@

$(BUILD_DIR)/ogg-runtime-user.o: src/user/ogg/ogg_runtime.c src/user/ogg/compat/stdlib.h src/user/ogg/compat/string.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/ogg/compat -c $< -o $@

$(BUILD_DIR)/ogg-decode-user.o: src/user/ogg/ogg_decode.c src/user/ogg/ogg_decode.h src/user/ogg/ivorbisfile.h src/user/ogg/ivorbiscodec.h src/user/ogg/libogg/include/ogg/ogg.h src/user/include/zxos.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/ogg/compat \
		-Isrc/user/ogg/libogg/include -Isrc/user/ogg -Isrc/user/include \
		-c $< -o $@

$(APP_PLAYWAV): $(BUILD_DIR)/playwav-user.o $(BUILD_DIR)/stc-player-user.o $(BUILD_DIR)/ay-mixer-user.o $(OGG_OBJS) $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/playwav-user.o $(BUILD_DIR)/stc-player-user.o $(BUILD_DIR)/ay-mixer-user.o $(OGG_OBJS)

$(BUILD_DIR)/host-oggdecode: tests/ogg-decode.c $(HOST_OGG_SRCS) src/user/ogg/ivorbisfile.h src/user/ogg/ivorbiscodec.h src/user/ogg/libogg/include/ogg/ogg.h
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -O2 -w -DHAVE_ALLOCA_H -DLITTLE_ENDIAN=1234 -DBIG_ENDIAN=4321 \
		-DBYTE_ORDER=1234 -Isrc/user/ogg/libogg/include -Isrc/user/ogg \
		$(HOST_OGG_SRCS) tests/ogg-decode.c -o $@ -lm

$(APP_PROTECT): $(BUILD_DIR)/protect-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/protect-user.o

$(APP_PROCESS_DEMO): $(BUILD_DIR)/process-demo-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/process-demo-user.o

$(APP_ARGS): $(BUILD_DIR)/args-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/args-user.o

$(APP_SLOTS): $(BUILD_DIR)/slots-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/slots-user.o

$(APP_WAITTEST): $(BUILD_DIR)/waittest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/waittest-user.o

$(APP_PRIOTEST): $(BUILD_DIR)/priotest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/priotest-user.o

$(APP_PTYTEST): $(BUILD_DIR)/ptytest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/ptytest-user.o

$(APP_USHELL): $(BUILD_DIR)/ushell-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/ushell-user.o

$(APP_HEAPTEST): $(BUILD_DIR)/heaptest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/heaptest-user.o

$(APP_IPCTEST): $(BUILD_DIR)/ipctest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/ipctest-user.o

$(APP_PIPETEST): $(BUILD_DIR)/pipetest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/pipetest-user.o

$(APP_SHMTEST): $(BUILD_DIR)/shmtst-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/shmtst-user.o

$(APP_CAPTEST): $(BUILD_DIR)/captest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/captest-user.o

$(APP_RTTEST): $(BUILD_DIR)/rttest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/rttest-user.o

$(APP_XFRTEST): $(BUILD_DIR)/xfrtest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/xfrtest-user.o

$(APP_AUDTEST): $(BUILD_DIR)/audittest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/audittest-user.o

$(APP_ASLRTEST): $(BUILD_DIR)/aslrtest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/aslrtest-user.o

$(APP_SSPTEST): $(BUILD_DIR)/ssptest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/ssptest-user.o

$(BUILD_DIR)/zx48-user.o: src/user/zx48.c src/user/zx48_tap_stream.h src/user/z80/z80.h src/user/zx48_timing.h src/user/zx48_tap.h src/user/zx48_pulse.h src/user/zx48_tzx.h src/user/zx48_z80.h src/user/zx48_log.h src/user/zx48_paging.h src/user/zx48_fdc.h src/user/upd765.h src/user/include/zxos.h src/abi/syscall.h src/user/beeper_mixer.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(ZX48_FDC_OBJ): src/user/zx48_fdc.c src/user/zx48_fdc.h src/user/upd765.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(ZX48_LOG_OBJ): src/user/zx48_log.c src/user/zx48_log.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zx48-tap-user.o: src/user/zx48_tap.c src/user/zx48_tap.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/zx48-tap-stream-user.o: src/user/zx48_tap_stream.c src/user/zx48_tap_stream.h src/user/zx48_tap.h src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(BUILD_DIR)/zx48-pulse-user.o: src/user/zx48_pulse.c src/user/zx48_pulse.h src/user/zx48_tap.h src/user/zx48_tzx.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/zx48-tzx-user.o: src/user/zx48_tzx.c src/user/zx48_tzx.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/zx48-z80-user.o: src/user/zx48_z80.c src/user/zx48_z80.h src/user/z80/z80.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/z80-core-user.o: src/user/z80/z80.c src/user/z80/z80.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -std=c99 -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -DZX_FREESTANDING -c $< -o $@

$(APP_ZX48): $(ZX48_LOG_OBJ) $(ZX48_FDC_OBJ) $(BUILD_DIR)/zx48-user.o $(BUILD_DIR)/zx48-tap-user.o $(BUILD_DIR)/zx48-tap-stream-user.o $(BUILD_DIR)/zx48-tzx-user.o $(BUILD_DIR)/zx48-pulse-user.o $(BUILD_DIR)/zx48-z80-user.o $(BUILD_DIR)/ay-mixer-user.o $(BUILD_DIR)/beeper-mixer-user.o $(BUILD_DIR)/pcm-sink-user.o $(BUILD_DIR)/spectrum-input-user.o $(BUILD_DIR)/z80-core-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(ZX48_LOG_OBJ) $(ZX48_FDC_OBJ) $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/zx48-user.o $(BUILD_DIR)/zx48-tap-user.o $(BUILD_DIR)/zx48-tap-stream-user.o $(BUILD_DIR)/zx48-tzx-user.o $(BUILD_DIR)/zx48-pulse-user.o $(BUILD_DIR)/zx48-z80-user.o $(BUILD_DIR)/ay-mixer-user.o $(BUILD_DIR)/beeper-mixer-user.o $(BUILD_DIR)/pcm-sink-user.o $(BUILD_DIR)/spectrum-input-user.o $(BUILD_DIR)/z80-core-user.o

$(BUILD_DIR)/ay-mixer-user.o: src/user/ay_mixer.c src/user/ay_mixer.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user -c $< -o $@

$(BUILD_DIR)/stc-player-user.o: src/user/stc_player.c src/user/stc_player.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user -c $< -o $@

$(BUILD_DIR)/beeper-mixer-user.o: src/user/beeper_mixer.c src/user/beeper_mixer.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user -c $< -o $@

$(BUILD_DIR)/pcm-sink-user.o: src/user/pcm_sink.c src/user/pcm_sink.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user -c $< -o $@

$(BUILD_DIR)/ay-stream-user.o: src/user/ay_stream.c src/user/ay_stream.h src/user/pcm_sink.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user -c $< -o $@

$(BUILD_DIR)/sshd-user.o: src/user/sshd.c src/user/include/zxos.h src/abi/syscall.h src/user/crypto/ssh_chachapoly.h src/user/crypto/ssh_aesgcm.h src/user/crypto/aes_gcm.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

$(APP_SSHD): $(BUILD_DIR)/sshd-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(USER_SHA256_OBJ) $(USER_SHA512_OBJ) $(USER_ED25519_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_AESGCM_OBJ) $(USER_SSH_AESGCM_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(USER_SHA256_OBJ) $(USER_SHA512_OBJ) $(USER_ED25519_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_AESGCM_OBJ) $(USER_SSH_AESGCM_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ) $(BUILD_DIR)/sshd-user.o

$(KERNEL_ENTRY_OBJ): src/kernel/entry.S
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(KERNEL_ISR_OBJ): src/kernel/interrupts.S
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(KERNEL_DEVICES_OBJ): src/kernel/devices.c src/kernel/interrupts.h src/kernel/ac97.h src/kernel/acpi.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_AHCI_OBJ): src/kernel/ahci.c src/kernel/ahci.h src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_AC97_OBJ): src/kernel/ac97.c src/kernel/ac97.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_FAT_OBJ): src/kernel/fat16.c src/kernel/fat16.h src/kernel/ahci.h src/boot/bootinfo.h src/kernel/unicode_fold.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/unicode-fold.c: scripts/gen-unicode-fold.py src/kernel/unicode_fold.h
	@mkdir -p $(BUILD_DIR)
	python3 scripts/gen-unicode-fold.py $@

$(KERNEL_UNICODE_OBJ): $(BUILD_DIR)/unicode-fold.c src/kernel/unicode_fold.h src/boot/bootinfo.h
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-Isrc/kernel \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_NET_OBJ): src/kernel/net.c src/kernel/net.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_ACPI_OBJ): src/kernel/acpi.c src/kernel/acpi.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(KERNEL_BIN): $(KERNEL_OBJECTS) src/kernel/kernel.ld
	$(LD_LLD) -T src/kernel/kernel.ld -nostdlib -o $(KERNEL_ELF) $(KERNEL_OBJECTS)
	$(LLVM_OBJCOPY) -O binary $(KERNEL_ELF) $@

$(BUILD_DIR)/KERNEL%.BIN: $(KERNEL_OBJECTS) src/kernel/kernel.ld
	@idx=$*; base=$$(printf '0x%x' $$((0x200000 + idx * 0x10000))); \
	$(LD_LLD) -T src/kernel/kernel.ld --defsym=__kernel_base=$$base -nostdlib -o $(BUILD_DIR)/kernel$$idx.elf $(KERNEL_OBJECTS); \
	$(LLVM_OBJCOPY) -O binary $(BUILD_DIR)/kernel$$idx.elf $@

$(EFI_APP): $(BUILD_DIR)/uefi.obj
	@mkdir -p $(EFI_BOOT_DIR)
	$(LLD_LINK) /subsystem:efi_application /entry:efi_main /nodefaultlib \
		/machine:x64 /out:$@ $<

run: image
	./scripts/run-qemu.sh $(DISK_IMAGE)

clean:
	rm -f $(ZX48_LOG_OBJ) $(BUILD_DIR)/vfs.o $(BUILD_DIR)/playwav-user.o $(OGG_OBJS) $(BUILD_DIR)/host-oggdecode
	rm -f $(BUILD_DIR)/uefi.obj $(KERNEL_OBJ) $(KERNEL_TTY_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(BUILD_DIR)/hello-user.o $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/zx48-fp-user.o $(BUILD_DIR)/spectrum-input-user.o $(BUILD_DIR)/draw-user.o $(BUILD_DIR)/mc-user.o $(BUILD_DIR)/MC.ELF $(BUILD_DIR)/zxfm-user.o $(BUILD_DIR)/stc-player-user.o $(BUILD_DIR)/ay-mixer-user.o $(BUILD_DIR)/protect-user.o $(BUILD_DIR)/process-demo-user.o $(BUILD_DIR)/args-user.o $(BUILD_DIR)/slots-user.o $(BUILD_DIR)/waittest-user.o $(BUILD_DIR)/priotest-user.o $(BUILD_DIR)/ptytest-user.o $(BUILD_DIR)/ushell-user.o $(BUILD_DIR)/heaptest-user.o $(BUILD_DIR)/ipctest-user.o $(BUILD_DIR)/pipetest-user.o $(BUILD_DIR)/shmtst-user.o $(BUILD_DIR)/captest-user.o $(BUILD_DIR)/rttest-user.o $(BUILD_DIR)/xfrtest-user.o $(BUILD_DIR)/audittest-user.o $(BUILD_DIR)/aslrtest-user.o $(BUILD_DIR)/ssptest-user.o $(BUILD_DIR)/sshd-user.o $(BUILD_DIR)/zx48-user.o $(BUILD_DIR)/zx48-tap-user.o $(BUILD_DIR)/zx48-tap-stream-user.o $(BUILD_DIR)/zx48-tzx-user.o $(BUILD_DIR)/zx48-pulse-user.o $(BUILD_DIR)/zx48-z80-user.o $(ZX48_FDC_OBJ) $(BUILD_DIR)/beeper-mixer-user.o $(BUILD_DIR)/z80-core-user.o $(APP_HELLO) $(APP_BASIC) $(APP_DRAW) $(APP_ZXFM) $(APP_PROTECT) $(APP_PROCESS_DEMO) $(APP_ARGS) $(APP_SLOTS) $(APP_WAITTEST) $(APP_PRIOTEST) $(APP_PTYTEST) $(APP_USHELL) $(APP_HEAPTEST) $(APP_IPCTEST) $(APP_PIPETEST) $(APP_SHMTEST) $(APP_CAPTEST) $(APP_RTTEST) $(APP_XFRTEST) $(APP_AUDTEST) $(APP_ASLRTEST) $(APP_SSPTEST) $(APP_SSHD) $(APP_ZX48) $(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_ACPI_OBJ) $(KERNEL_FAT_OBJ) \
		$(KERNEL_ELF) $(KERNEL_BIN) $(EFI_APP) $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(USER_SHA256_OBJ) $(USER_DRBG_OBJ) $(USER_AES_OBJ) $(USER_CHACHAPOLY_OBJ) $(USER_AESGCM_OBJ) $(USER_SSH_AESGCM_OBJ) $(USER_SSH_PACKET_OBJ) $(USER_SSH_TRANSPORT_OBJ) $(USER_X25519_OBJ) $(USER_SSH_KEX_OBJ) $(KERNEL_NET_OBJ)
	rm -f $(KERNEL_VARIANT_BINS) $(KERNEL_VARIANT_ELFS)

$(BUILD_DIR)/vfs.o: src/kernel/vfs.c src/kernel/vfs.h src/kernel/fat16.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/file-io-user.o: src/user/file_io.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror \
		-ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
		-fno-pic -fno-pie -Isrc/user/include -c $< -o $@

.PHONY: test-vfs-storage test-console-line-editor-vm test-process-vm test-protection-vm test-fpu-context-vm test-acpi-vm test-security-vm test-args-vm test-process-slots-vm test-wait-vm test-priority-vm test-pty-vm test-heap-vm test-ipc-vm test-aslr-vm test-ssp-vm test-console-vm test-pipe-vm test-shm-vm test-cap-vm test-rights-vm test-handle-transfer-vm test-audit-vm test-kaslr-vm
test-vfs-storage:
	@mkdir -p $(BUILD_DIR)
	python3 scripts/gen-unicode-fold.py $(BUILD_DIR)/unicode-fold.c
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Isrc/kernel -Isrc/abi \
		tests/vfs-storage.c src/kernel/vfs.c src/kernel/fat16.c $(BUILD_DIR)/unicode-fold.c \
		-o $(BUILD_DIR)/test-vfs-storage
	bash scripts/test-vfs-storage.sh $(BUILD_DIR)/test-vfs-storage

test-console-line-editor-vm: image
	python3 scripts/test-console-line-editor-vm.py

test-process-vm: image
	python3 scripts/test-process-vm.py

test-protection-vm: image
	python3 scripts/test-protection-vm.py

test-fpu-context-vm: fpu-context-app image
	python3 scripts/test-fpu-context-vm.py

test-acpi-vm: image
	python3 scripts/test-acpi-vm.py

test-security-vm: image
	python3 scripts/test-security-vm.py

test-args-vm: image
	python3 scripts/test-args-vm.py

test-process-slots-vm: image
	python3 scripts/test-process-slots-vm.py

test-wait-vm: image
	python3 scripts/test-wait-vm.py

test-priority-vm: image
	python3 scripts/test-priority-vm.py

test-pty-vm: image
	python3 scripts/test-pty-vm.py

test-heap-vm: image
	python3 scripts/test-heap-vm.py

test-ipc-vm: image
	python3 scripts/test-ipc-vm.py

test-aslr-vm: image
	python3 scripts/test-aslr-vm.py

test-ssp-vm: image
	python3 scripts/test-ssp-vm.py

test-console-vm: image
	python3 scripts/test-console-vm.py

test-pipe-vm: image
	python3 scripts/test-pipe-vm.py

test-shm-vm: image
	python3 scripts/test-shm-vm.py

test-cap-vm: image
	python3 scripts/test-cap-vm.py

test-rights-vm: image
	python3 scripts/test-rights-vm.py

test-handle-transfer-vm: image
	python3 scripts/test-handle-transfer-vm.py

test-audit-vm: image
	python3 scripts/test-audit-vm.py

test-kaslr-vm: image
	python3 scripts/test-kaslr-vm.py

.PHONY: file-io-app
file-io-app: $(BUILD_DIR)/FDTEST.ELF
$(BUILD_DIR)/fdtest-user.o: tests/file-io-app.c src/user/include/zxos.h src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -O2 -Wall -Wextra -Werror -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone -fno-pic -fno-pie -Isrc/user/include -c $< -o $@
$(BUILD_DIR)/FDTEST.ELF: $(BUILD_DIR)/fdtest-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib --emit-relocs -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/file-io-user.o $(BUILD_DIR)/fdtest-user.o
