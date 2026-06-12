/*
 * Gummy OS - Clock Application
 *
 * Basit bir dijital saat, WM uzerinden kendi penceresini olusturur
 * ve saniyede bir ekranini gunceller.
 */

#include "../src/ipc.h"
#include <stdint.h>

#define SYS_EXIT 2
#define SYS_SEND 3
#define SYS_RECV 4
#define SYS_GET_TICKS 23
#define SYS_YIELD 27

#define IPC_TASK_WM 3

static uint32_t sys_get_ticks(void) {
  uint32_t ret;
  __asm__ volatile("mov $23, %%eax; int $0x80; mov %%eax, %0" : "=r"(ret) : : "eax","ebx","ecx","edx");
  return ret;
}

static uint32_t sys_send(uint32_t target, message_t *msg) {
  uint32_t ret;
  __asm__ volatile("mov $3, %%eax; mov %1, %%ebx; mov %2, %%ecx; int $0x80; mov %%eax, %0" : "=r"(ret) : "r"(target), "r"(msg) : "eax","ebx","ecx","edx","memory");
  return ret;
}

static uint32_t sys_recv(message_t *msg) {
  uint32_t ret;
  __asm__ volatile("mov $4, %%eax; mov %1, %%ebx; int $0x80; mov %%eax, %0" : "=r"(ret) : "r"(msg) : "eax","ebx","ecx","edx","memory");
  return ret;
}

static void sys_yield(void) {
  __asm__ volatile("mov $27, %%eax; int $0x80" : : : "eax","ebx","ecx","edx","memory");
}

static void draw_str(int win_id, uint32_t x, uint32_t y, const char *s) {
  message_t msg;
  uint32_t cx = x;
  while (*s) {
    uint32_t chars = 0;
    int count = 0;
    for (int i = 0; i < 4 && *s; i++) {
      chars |= ((uint32_t)(*s) << (i * 8));
      s++;
      count++;
    }
    msg.type = IPC_MSG_WM_DRAW_TEXT;
    msg.data1 = (win_id & 0xFF) | ((cx & 0xFFF) << 8) | ((y & 0xFFF) << 20);
    msg.data2 = chars;
    sys_send(IPC_TASK_WM, &msg);
    cx += count * 8;
  }
}

static void flush_wm(void) {
  message_t msg;
  msg.type = IPC_MSG_WM_FLUSH;
  msg.data1 = 0;
  msg.data2 = 0;
  sys_send(IPC_TASK_WM, &msg);
}

void _start(void) {
  /* 1. WM'den pencere talep et (Genislik 160, Yukseklik 60) */
  message_t msg;
  msg.type = IPC_MSG_WM_CREATE_WINDOW;
  msg.data1 = 160 | (60 << 16);
  msg.data2 = 0x00111827; // Koyu arkaplan
  sys_send(IPC_TASK_WM, &msg);

  /* 2. WM'nin onayini ve win_id'yi bekle */
  int win_id = -1;
  while (1) {
    if (sys_recv(&msg) == 0 && msg.type == IPC_MSG_WM_CREATE_WINDOW) {
      win_id = msg.data1;
      break;
    }
  }

  uint32_t s = 0, m = 30, h = 14; /* Baslangic saati 14:30:00 */
  uint32_t last_tick = sys_get_ticks();

  while (1) {
    uint32_t now = sys_get_ticks();
    /* Sistem tick hizi 100 Hz */
    if (now - last_tick >= 100) {
      last_tick = now;
      s++;
      if (s >= 60) { s = 0; m++; }
      if (m >= 60) { m = 0; h++; }
      if (h >= 24) { h = 0; }

      /* Saati string'e donustur (HH:MM:SS) */
      char time_str[9];
      time_str[0] = '0' + (h / 10);
      time_str[1] = '0' + (h % 10);
      time_str[2] = ':';
      time_str[3] = '0' + (m / 10);
      time_str[4] = '0' + (m % 10);
      time_str[5] = ':';
      time_str[6] = '0' + (s / 10);
      time_str[7] = '0' + (s % 10);
      time_str[8] = '\0';

      /* Ekrana ciz ve tazelemeyi tetikle */
      draw_str(win_id, 45, 25, time_str);
      flush_wm();
    } else {
      sys_yield();
    }
  }
}
