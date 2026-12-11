CLANG ?= clang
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
DISK_IMAGE := $(BUILD_DIR)/ZXFusion.img
APP_HELLO := $(BUILD_DIR)/HELLO.ELF
APP_BASIC := $(BUILD_DIR)/BASIC.ELF
APP_DRAW := $(BUILD_DIR)/DRAW.ELF
APP_ZXFM := $(BUILD_DIR)/ZXFM.ELF
APP_PROTECT := $(BUILD_DIR)/PROTECT.ELF
USER_RUNTIME_OBJ := $(BUILD_DIR)/user-runtime.o
USER_SYSCALL_OBJ := $(BUILD_DIR)/user-syscall.o

.PHONY: all image run clean

all: image

image: $(EFI_APP) $(KERNEL_BIN) $(APP_HELLO) $(APP_BASIC) $(APP_DRAW) $(APP_ZXFM) $(APP_PROTECT)
	./scripts/build-image.sh

$(BUILD_DIR)/uefi.obj: src/boot/uefi.c src/boot/bootinfo.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-pc-win32-coff -O2 -Wall -Wextra -Werror \
		-ffreestanding -fshort-wchar -fno-stack-protector -fno-builtin \
		-mno-red-zone -c $< -o $@

$(KERNEL_OBJ): src/kernel/kernel.c src/kernel/memory.h src/kernel/elf64.h src/kernel/ahci.h src/kernel/fat16.h src/boot/bootinfo.h src/abi/syscall.h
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

$(USER_RUNTIME_OBJ): src/user/runtime.S
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(USER_SYSCALL_OBJ): src/user/syscall.S src/abi/syscall.h
	@mkdir -p $(BUILD_DIR)
	$(CLANG) --target=x86_64-unknown-none-elf -c $< -o $@

$(APP_HELLO): $(BUILD_DIR)/hello-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/hello-user.o

$(APP_BASIC): $(BUILD_DIR)/basic-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/basic-user.o

$(APP_DRAW): $(BUILD_DIR)/draw-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/draw-user.o

$(APP_ZXFM): $(BUILD_DIR)/zxfm-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/zxfm-user.o

$(APP_PROTECT): $(BUILD_DIR)/protect-user.o $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) src/user/app.ld
	$(LD_LLD) -T src/user/app.ld -nostdlib -o $@ $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(BUILD_DIR)/protect-user.o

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

$(KERNEL_BIN): $(KERNEL_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_FAT_OBJ) src/kernel/kernel.ld
	$(LD_LLD) -T src/kernel/kernel.ld -nostdlib -o $(KERNEL_ELF) \
		$(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_FAT_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(KERNEL_OBJ)
	$(LLVM_OBJCOPY) -O binary $(KERNEL_ELF) $@

$(EFI_APP): $(BUILD_DIR)/uefi.obj
	@mkdir -p $(EFI_BOOT_DIR)
	$(LLD_LINK) /subsystem:efi_application /entry:efi_main /nodefaultlib \
		/machine:x64 /out:$@ $<

run: image
	./scripts/run-qemu.sh $(DISK_IMAGE)

clean:
	rm -f $(BUILD_DIR)/uefi.obj $(KERNEL_OBJ) $(BUILD_DIR)/memory.o $(BUILD_DIR)/elf64.o $(BUILD_DIR)/hello-user.o $(BUILD_DIR)/basic-user.o $(BUILD_DIR)/draw-user.o $(BUILD_DIR)/mc-user.o $(BUILD_DIR)/MC.ELF $(BUILD_DIR)/zxfm-user.o $(BUILD_DIR)/protect-user.o $(APP_HELLO) $(APP_BASIC) $(APP_DRAW) $(APP_ZXFM) $(APP_PROTECT) $(KERNEL_ENTRY_OBJ) $(KERNEL_ISR_OBJ) $(KERNEL_DEVICES_OBJ) $(KERNEL_AHCI_OBJ) $(KERNEL_FAT_OBJ) \
		$(KERNEL_ELF) $(KERNEL_BIN) $(EFI_APP) $(USER_RUNTIME_OBJ) $(USER_SYSCALL_OBJ) $(DISK_IMAGE)
