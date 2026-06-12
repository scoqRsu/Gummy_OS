@echo off
echo ===================================
echo   Gummy OS - Build Script
echo ===================================
echo.

::
:: DERLEME BAYRAKLARI
::
:: -ffreestanding   : Standart C kutuphanesi yok
:: -nostdlib        : Standart baslangic dosyalari yok
:: -O2              : Optimizasyon seviyesi 2
:: -Wall -Wextra    : Tum uyarilari goster
::
:: KRITIK - SSE/MMX/AVX YASAGI:
:: Clang, -O2 ile VGA bellek dongulerine otomatik vektorlesme uygulayabilir
:: ve movaps / xmmN gibi SSE/AVX komutlari uretir. Bu komutlar protected-mode
:: kernel'de desteklenmediginden #UD (Invalid Opcode) + Triple Fault oluşur.
:: -mno-sse -mno-sse2 -mno-avx -mno-mmx bayraklari bunu tamamen engeller.
::
set CFLAGS=-ffreestanding -O2 -Wall -Wextra -mno-sse -mno-sse2 -mno-avx -mno-mmx -march=i686
set TARGET=-target i686-elf

echo [1] Klasorler hazirlaniyor...
mkdir build 2>nul
del /Q build\*.* 2>nul

echo [2] Assembly: boot.s derleniyor...
clang %TARGET% -c src/boot.s -o build/boot.o
if %errorlevel% neq 0 (
    echo HATA: boot.s derlemesi basarisiz!
    pause
    exit /b 1
)

echo [3] Assembly: interrupts.s derleniyor...
clang %TARGET% -c src/interrupts.s -o build/interrupts.o
if %errorlevel% neq 0 (
    echo HATA: interrupts.s derlemesi basarisiz!
    pause
    exit /b 1
)

echo [4] C: vga.c derleniyor...
clang %TARGET% -c src/vga.c -o build/vga.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: vga.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [5] C: gdt.c derleniyor...
clang %TARGET% -c src/gdt.c -o build/gdt.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: gdt.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [6] C: idt.c derleniyor...
clang %TARGET% -c src/idt.c -o build/idt.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: idt.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7] C: pmm.c derleniyor...
clang %TARGET% -c src/pmm.c -o build/pmm.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: pmm.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7b] Assembly: paging_asm.s derleniyor...
clang %TARGET% -c src/paging_asm.s -o build/paging_asm.o
if %errorlevel% neq 0 (
    echo HATA: paging_asm.s derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7c] C: paging.c derleniyor...
clang %TARGET% -c src/paging.c -o build/paging.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: paging.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7d] C: timer.c derleniyor...
clang %TARGET% -c src/timer.c -o build/timer.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: timer.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7e] C: task.c derleniyor...
clang %TARGET% -c src/task.c -o build/task.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: task.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7f] Assembly: task_asm.s derleniyor...
clang %TARGET% -c src/task_asm.s -o build/task_asm.o
if %errorlevel% neq 0 (
    echo HATA: task_asm.s derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7g] C: syscall.c derleniyor...
clang %TARGET% -c src/syscall.c -o build/syscall.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: syscall.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7h] C: elf.c derleniyor...
clang %TARGET% -c src/elf.c -o build/elf.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: elf.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7i] C: pci.c derleniyor...
clang %TARGET% -c src/pci.c -o build/pci.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: pci.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7j] C: e1000.c derleniyor...
clang %TARGET% -c src/e1000.c -o build/e1000.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: e1000.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7k] C: vfs.c derleniyor...
clang %TARGET% -c src/vfs.c -o build/vfs.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: vfs.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [7l] C: ahci.c derleniyor...
clang %TARGET% -c src/ahci.c -o build/ahci.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: ahci.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [8] C: kernel.c derleniyor...
clang %TARGET% -c src/kernel.c -o build/kernel.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: kernel.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [9] LLD ile kernel ELF birlestiriliyor...
ld.lld -T linker.ld -o build/kernel.elf build/boot.o build/interrupts.o build/vga.o build/gdt.o build/idt.o build/pmm.o build/paging_asm.o build/paging.o build/timer.o build/task.o build/task_asm.o build/syscall.o build/elf.o build/pci.o build/e1000.o build/vfs.o build/ahci.o build/kernel.o -nostdlib
if %errorlevel% neq 0 (
    echo HATA: Kernel linkleme basarisiz!
    pause
    exit /b 1
)

echo [9] Kernel ELF olusturuldu.
echo.

:: ============================================================
:: KULLANICI MODULLERI DERLEME (Dis ELF Binary)
:: ============================================================
echo [10] Kullanici modulleri derleniyor...

echo [10a] C: keyboard.c derleniyor...
clang %TARGET% -c modules/keyboard.c -o build/keyboard.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: keyboard.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [10b] LLD ile keyboard.elf birlestiriliyor...
ld.lld -T modules/link_module.ld -o build/keyboard.elf build/keyboard.o -nostdlib
if %errorlevel% neq 0 (
    echo HATA: keyboard linkleme basarisiz!
    pause
    exit /b 1
)

echo [10c] Keyboard modulu ELF olusturuldu.
echo.

echo [10d] C: shell.c derleniyor...
clang %TARGET% -c modules/shell.c -o build/shell.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: shell.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [10e] LLD ile shell.elf birlestiriliyor...
ld.lld -T modules/link_module.ld -o build/shell.elf build/shell.o -nostdlib
if %errorlevel% neq 0 (
    echo HATA: shell linkleme basarisiz!
    pause
    exit /b 1
)

echo [10f] Shell modulu ELF olusturuldu.
echo.

echo [10f-1] C: hello.c derleniyor...
clang %TARGET% -c modules/hello.c -o build/hello.o %CFLAGS%
if %errorlevel% neq 0 (
    echo HATA: hello.c derlemesi basarisiz!
    pause
    exit /b 1
)

echo [10f-2] LLD ile hello.elf birlestiriliyor...
ld.lld -T modules/link_module.ld -o build/hello.elf build/hello.o -nostdlib
if %errorlevel% neq 0 (
    echo HATA: hello linkleme basarisiz!
    pause
    exit /b 1
)

echo [10f-3] Hello uygulamasi ELF olusturuldu.
echo.

echo [10g] RAM disk dosyalari hazirlaniyor...
mkdir build\initrd 2>nul
del /Q build\initrd\*.* 2>nul
(
    echo Merhaba Gummy OS RAM disk!
    echo Bu dosya fs.tar icinden okunuyor.
) > build\initrd\merhaba.txt
(
    echo Gummy OS salt okunur RAM disk.
    echo Komutlar: ls, cat merhaba.txt, cat readme.txt, run hello.elf
) > build\initrd\readme.txt
copy /Y build\hello.elf build\initrd\hello.elf >nul
tar -cf build\fs.tar -C build\initrd merhaba.txt readme.txt hello.elf
if %errorlevel% neq 0 (
    echo HATA: fs.tar olusturulamadi!
    pause
    exit /b 1
)

echo [10h] build\fs.tar olusturuldu.
echo.

echo ===================================
echo   Derleme basarili!
echo ===================================
echo.

echo [11] QEMU baslatiliyor...
:: -no-reboot  : Triple fault/CPU reset olursa yeniden baslatma, bekle
:: -d int,cpu_reset : Terminale kesme (int) ve CPU reset loglarini yaz
:: -initrd     : keyboard.elf, shell.elf ve fs.tar modullerini initrd olarak yukle
qemu-system-i386 -vga std -kernel build/kernel.elf -initrd "build/keyboard.elf,build/shell.elf,build/fs.tar" -netdev user,id=u1 -device e1000,netdev=u1 -object filter-dump,id=f1,netdev=u1,file=network.pcap -no-reboot

echo.
echo Islem tamam!
pause