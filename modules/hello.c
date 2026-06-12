#include "../src/gummy_api.h"

static void sys_print(const char *str) {
  __asm__ volatile(
      "mov $1, %%eax\n"
      "mov %0, %%ebx\n"
      "mov $0x0A, %%ecx\n"
      "int $0x80\n"
      :
      : "r"(str)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
}

static void sys_exit(void) {
  __asm__ volatile(
      "mov $2, %%eax\n"
      "int $0x80\n"
      :
      :
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
}

void _start(void) {
  sys_print("\n[HELLO.ELF] Merhaba! Ben TAR icinden yuklenen dis bir programim!\n");
  sys_exit();
}