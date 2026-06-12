/*
 * Gummy OS - Test Modülü (Dış ELF Binary)
 *
 * Bu dosya çekirdekten BAĞIMSIZ olarak derlenir.
 * Kendi başına çalışan bir ELF çalıştırılabilir dosya üretir.
 *
 * Çekirdeğin hiçbir header'ını veya fonksiyonunu kullanmaz.
 * Çekirdekle iletişim SADECE syscall (int 0x80) üzerinden yapılır:
 *   EAX=1 (sys_print): EBX=string adresi, ECX=renk
 *   EAX=2 (sys_exit) : Görevi sonlandır
 *   EAX=3 (sys_send) : EBX=hedef task id, ECX=message_t*
 *   EAX=4 (sys_recv) : EBX=message_t* (bloklanir)
 *
 * Derleme:
 *   clang -target i686-elf -ffreestanding -nostdlib -c test_module.c
 *   ld.lld -T link_module.ld -o test_module.elf test_module.o
 */

#include "../src/ipc.h"

/* ============================================================ */
/*              SYSCALL YARDIMCI FONKSİYONLARI                 */
/* ============================================================ */

/*
 * sys_print - Çekirdeğe ekrana yazı yazma isteği gönderir.
 *
 * int 0x80, EAX=1, EBX=string, ECX=renk
 */
static void sys_print(const char *str, unsigned int color) {
  __asm__ volatile(
      "mov $1, %%eax\n"
      "mov %0, %%ebx\n"
      "mov %1, %%ecx\n"
      "int $0x80\n"
      :
      : "r"(str), "r"(color)
      : "eax", "ebx", "ecx");
}

/*
 * sys_exit - Çekirdeğe görev sonlandırma isteği gönderir.
 *
 * int 0x80, EAX=2
 */
static void sys_exit(void) {
  __asm__ volatile(
      "mov $2, %%eax\n"
      "int $0x80\n"
      :
      :
      : "eax");
}

static unsigned int sys_send(unsigned int target_id, const message_t *msg) {
  unsigned int ret;
  __asm__ volatile(
      "mov $3, %%eax\n"
      "mov %1, %%ebx\n"
      "mov %2, %%ecx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(target_id), "r"(msg)
      : "eax", "ebx", "ecx");
  return ret;
}

static unsigned int sys_recv(message_t *msg) {
  unsigned int ret;
  __asm__ volatile(
      "mov $4, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(msg)
      : "eax", "ebx");
  return ret;
}

/* ============================================================ */
/*              MODÜL GİRİŞ NOKTASI                            */
/* ============================================================ */

/*
 * _start - ELF giriş noktası.
 *
 * Linker scripti bu fonksiyonu ENTRY olarak belirler.
 * C runtime (crt0) yoktur — doğrudan bu fonksiyon çalışır.
 */
void _start(void) {
  message_t ping;
  message_t response;

  sys_print(">>> Modul: Kernel'e PING gonderiliyor...\n", 0x0E);

  ping.sender_id = IPC_TASK_MODULE;
  ping.type = IPC_MSG_PING;
  ping.data1 = 0x1111;
  ping.data2 = 0x2222;

  if (sys_send(IPC_TASK_KERNEL, &ping) != 0) {
    sys_print(">>> Modul: PING gonderilemedi!\n", 0x0C);
    sys_exit();
  }

  sys_print(">>> Modul: PONG bekleniyor...\n", 0x0B);

  if (sys_recv(&response) != 0) {
    sys_print(">>> Modul: sys_recv hatasi!\n", 0x0C);
    sys_exit();
  }

  if (response.type == IPC_MSG_PONG) {
    sys_print(">>> Modul: PONG alindi, cikiliyor.\n", 0x0A);
  } else {
    sys_print(">>> Modul: Beklenmeyen mesaj alindi!\n", 0x0C);
  }

  sys_exit();

  /* Buraya asla ulaşılmamalı */
  while (1) {
    __asm__ volatile("nop");
  }
}
