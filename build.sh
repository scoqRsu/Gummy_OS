#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

CFLAGS=(
  -ffreestanding
  -O2
  -Wall
  -Wextra
  -mno-sse
  -mno-sse2
  -mno-avx
  -mno-mmx
  -march=i686
)
TARGET=(-target i686-elf)

say() {
  printf "%s\n" "$1"
}

say "==================================="
say "  Gummy OS - Build Script (Linux)"
say "==================================="

say "[1] Preparing folders..."
mkdir -p build
rm -f build/*.o build/*.elf build/fs.tar
rm -rf build/initrd

say "[2] Assembling boot.s..."
clang "${TARGET[@]}" -c src/boot.s -o build/boot.o

say "[3] Assembling interrupts.s..."
clang "${TARGET[@]}" -c src/interrupts.s -o build/interrupts.o

say "[4] Compiling vga.c..."
clang "${TARGET[@]}" -c src/vga.c -o build/vga.o "${CFLAGS[@]}"

say "[5] Compiling gdt.c..."
clang "${TARGET[@]}" -c src/gdt.c -o build/gdt.o "${CFLAGS[@]}"

say "[6] Compiling idt.c..."
clang "${TARGET[@]}" -c src/idt.c -o build/idt.o "${CFLAGS[@]}"

say "[7] Compiling pmm.c..."
clang "${TARGET[@]}" -c src/pmm.c -o build/pmm.o "${CFLAGS[@]}"

say "[7b] Assembling paging_asm.s..."
clang "${TARGET[@]}" -c src/paging_asm.s -o build/paging_asm.o

say "[7c] Compiling paging.c..."
clang "${TARGET[@]}" -c src/paging.c -o build/paging.o "${CFLAGS[@]}"

say "[7d] Compiling timer.c..."
clang "${TARGET[@]}" -c src/timer.c -o build/timer.o "${CFLAGS[@]}"

say "[7e] Compiling task.c..."
clang "${TARGET[@]}" -c src/task.c -o build/task.o "${CFLAGS[@]}"

say "[7f] Assembling task_asm.s..."
clang "${TARGET[@]}" -c src/task_asm.s -o build/task_asm.o

say "[7g] Compiling syscall.c..."
clang "${TARGET[@]}" -c src/syscall.c -o build/syscall.o "${CFLAGS[@]}"

say "[7h] Compiling elf.c..."
clang "${TARGET[@]}" -c src/elf.c -o build/elf.o "${CFLAGS[@]}"

say "[7i] Compiling pci.c..."
clang "${TARGET[@]}" -c src/pci.c -o build/pci.o "${CFLAGS[@]}"

say "[7j] Compiling e1000.c..."
clang "${TARGET[@]}" -c src/e1000.c -o build/e1000.o "${CFLAGS[@]}"

say "[7k] Compiling gfx.c..."
clang "${TARGET[@]}" -c src/gfx.c -o build/gfx.o "${CFLAGS[@]}"

say "[7l] Compiling vfs.c..."
clang "${TARGET[@]}" -c src/vfs.c -o build/vfs.o "${CFLAGS[@]}"

say "[7m] Compiling ahci.c..."
clang "${TARGET[@]}" -c src/ahci.c -o build/ahci.o "${CFLAGS[@]}"

say "[7n] Compiling iso9660.c..."
clang "${TARGET[@]}" -c src/iso9660.c -o build/iso9660.o "${CFLAGS[@]}"

say "[7o] Compiling gpt.c..."
clang "${TARGET[@]}" -c src/gpt.c -o build/gpt.o "${CFLAGS[@]}"

say "[7p] Compiling ext2.c..."
clang "${TARGET[@]}" -c src/ext2.c -o build/ext2.o "${CFLAGS[@]}"

say "[8] Compiling kernel.c..."
clang "${TARGET[@]}" -c src/kernel.c -o build/kernel.o "${CFLAGS[@]}"

say "[9] Linking kernel.elf..."
ld.lld -T linker.ld -o build/kernel.elf \
  build/boot.o \
  build/interrupts.o \
  build/vga.o \
  build/gdt.o \
  build/idt.o \
  build/pmm.o \
  build/paging_asm.o \
  build/paging.o \
  build/timer.o \
  build/task.o \
  build/task_asm.o \
  build/syscall.o \
  build/elf.o \
  build/pci.o \
  build/e1000.o \
  build/gfx.o \
  build/vfs.o \
  build/ahci.o \
  build/iso9660.o \
  build/gpt.o \
  build/ext2.o \
  build/kernel.o \
  -nostdlib

say "[10] Building user modules..."

say "[10a] Compiling keyboard.c..."
clang "${TARGET[@]}" -c modules/keyboard.c -o build/keyboard.o "${CFLAGS[@]}"

say "[10b] Linking keyboard.elf..."
ld.lld -T modules/link_module.ld -o build/keyboard.elf build/keyboard.o -nostdlib

say "[10c] Compiling shell.c..."
clang "${TARGET[@]}" -c modules/shell.c -o build/shell.o "${CFLAGS[@]}"

say "[10d] Linking shell.elf..."
ld.lld -T modules/link_module.ld -o build/shell.elf build/shell.o -nostdlib

say "[10e] Compiling hello.c..."
clang "${TARGET[@]}" -c modules/hello.c -o build/hello.o "${CFLAGS[@]}"

say "[10f] Linking hello.elf..."
ld.lld -T modules/link_module.ld -o build/hello.elf build/hello.o -nostdlib

say "[10g] Compiling mouse.c..."
clang "${TARGET[@]}" -c modules/mouse.c -o build/mouse.o "${CFLAGS[@]}"

say "[10h] Linking mouse.elf..."
ld.lld -T modules/link_module.ld -o build/mouse.elf build/mouse.o -nostdlib

say "[10i] Compiling wm.c..."
clang "${TARGET[@]}" -c modules/wm.c -o build/wm.o "${CFLAGS[@]}"

say "[10j] Linking wm.elf..."
ld.lld -T modules/link_module.ld -o build/wm.elf build/wm.o -nostdlib

say "[10k] Compiling clock.c..."
clang "${TARGET[@]}" -c modules/clock.c -o build/clock.o "${CFLAGS[@]}"

say "[10l] Linking clock.elf..."
ld.lld -T modules/link_module.ld -o build/clock.elf build/clock.o -nostdlib

say "[10m] Preparing RAM disk files..."
mkdir -p build/initrd
cat > build/initrd/merhaba.txt <<'EOF'
Merhaba Gummy OS RAM disk!
This file is read from fs.tar.
EOF
cat > build/initrd/readme.txt <<'EOF'
Gummy OS read-only RAM disk.
Commands: ls, cat merhaba.txt, cat readme.txt, run hello.elf
EOF
cp -f build/hello.elf build/initrd/hello.elf

tar -cf build/fs.tar -C build/initrd merhaba.txt readme.txt hello.elf

say "[10n] build/fs.tar created."

say "==================================="
say "  Build successful!"
say "==================================="

say "[11] Creating ISO structure (isodir)..."
mkdir -p build/isodir/boot/grub
mkdir -p build/isodir/modules

cp build/kernel.elf build/isodir/boot/
cp build/keyboard.elf build/isodir/modules/
cp build/mouse.elf build/isodir/modules/
cp build/wm.elf build/isodir/modules/
cp build/shell.elf build/isodir/modules/
cp build/clock.elf build/isodir/modules/
cp build/fs.tar build/isodir/modules/

cat > build/isodir/boot/grub/grub.cfg <<'EOF'
set timeout=0
set default=0

menuentry "Gummy OS" {
    set gfxpayload=1024x768x32
    multiboot /boot/kernel.elf
    module /modules/keyboard.elf "kbd"
    module /modules/mouse.elf "mouse"
    module /modules/wm.elf "wm"
    module /modules/shell.elf "shell"
    module /modules/clock.elf "clock"
    module /modules/fs.tar "fs"
}
EOF

say "[12] Generating GummyOS.iso using grub-mkrescue..."
if command -v grub-mkrescue >/dev/null 2>&1; then
    grub-mkrescue -o GummyOS.iso build/isodir
    say "==================================="
    say "  GummyOS.iso created successfully!"
    say "==================================="
else
    say "=========================================================================="
    say "  ERROR: grub-mkrescue not found!"
    say "  Please install GRUB tools to build the ISO:"
    say "  sudo apt-get update && sudo apt-get install -y grub-common grub-pc-bin xorriso mtools"
    say "=========================================================================="
    exit 1
fi

say "Done. You can now boot GummyOS.iso in any VM or real hardware."
