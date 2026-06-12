/*
 * Gummy OS - Ring 3 PS/2 Fare Surucusu
 */

#include "../src/ipc.h"
#include <stdint.h>

#define SYS_EXIT 2
#define SYS_SEND 3
#define SYS_RECV 4
#define SYS_INB  5
#define SYS_OUTB 6
#define SYS_IRQ_SUBSCRIBE 7
#define SYS_GET_VBE_INFO 17

#define IPC_TASK_WM 3

typedef struct {
  uint32_t phys_base;
  uint32_t pitch;
  uint32_t width;
  uint32_t height;
  uint8_t bpp;
  uint8_t type;
  uint8_t reserved[2];
} vbe_info_t;

static uint8_t sys_inb(uint16_t port) {
  uint32_t ret;
  __asm__ volatile("mov $5, %%eax; mov %1, %%ebx; int $0x80; mov %%eax, %0"
                   : "=r"(ret) : "r"((uint32_t)port) : "eax", "ebx", "ecx", "edx");
  return (uint8_t)ret;
}

static void sys_outb(uint16_t port, uint8_t val) {
  __asm__ volatile("mov $6, %%eax; mov %0, %%ebx; mov %1, %%ecx; int $0x80"
                   : : "r"((uint32_t)port), "r"((uint32_t)val) : "eax", "ebx", "ecx", "edx");
}


static uint32_t sys_recv(message_t *msg) {
  uint32_t ret;
  __asm__ volatile("mov $4, %%eax; mov %1, %%ebx; int $0x80; mov %%eax, %0"
                   : "=r"(ret) : "r"(msg) : "eax", "ebx", "ecx", "edx", "memory");
  return ret;
}

static uint32_t sys_send(uint32_t target, message_t *msg) {
  uint32_t ret;
  __asm__ volatile("mov $3, %%eax; mov %1, %%ebx; mov %2, %%ecx; int $0x80; mov %%eax, %0"
                   : "=r"(ret) : "r"(target), "r"(msg) : "eax", "ebx", "ecx", "edx", "memory");
  return ret;
}

static uint32_t sys_irq_subscribe(uint32_t irq) {
  uint32_t ret;
  __asm__ volatile("mov $7, %%eax; mov %1, %%ebx; int $0x80; mov %%eax, %0"
                   : "=r"(ret) : "r"(irq) : "eax", "ebx", "ecx", "edx");
  return ret;
}

static void sys_get_vbe_info(vbe_info_t *info) {
  __asm__ volatile("mov $17, %%eax; mov %0, %%ebx; int $0x80"
                   : : "r"(info) : "eax", "ebx", "ecx", "edx", "memory");
}

static void mouse_wait(uint8_t type) {
  uint32_t timeout = 100000;
  if (type == 0) {
    while (timeout--) {
      if ((sys_inb(0x64) & 1) == 1) return;
    }
  } else {
    while (timeout--) {
      if ((sys_inb(0x64) & 2) == 0) return;
    }
  }
}

static void mouse_write(uint8_t a) {
  mouse_wait(1);
  sys_outb(0x64, 0xD4);
  mouse_wait(1);
  sys_outb(0x60, a);
}

static uint8_t mouse_read(void) {
  mouse_wait(0);
  return sys_inb(0x60);
}

void _start(void) {
  vbe_info_t vbe;
  sys_get_vbe_info(&vbe);

  uint32_t screen_w = vbe.width ? vbe.width : 1024;
  uint32_t screen_h = vbe.height ? vbe.height : 768;
  uint32_t mouse_x = screen_w / 2;
  uint32_t mouse_y = screen_h / 2;

  /* PS/2 Fare Hazirlik */
  mouse_wait(1);
  sys_outb(0x64, 0xA8); /* Enable Aux */
  
  mouse_wait(1);
  sys_outb(0x64, 0x20); /* Read Command Byte */
  uint8_t status = mouse_read();
  status |= 0x02;      /* Enable IRQ12 */
  status &= ~0x20;     /* Enable Mouse Clock */
  
  mouse_wait(1);
  sys_outb(0x64, 0x60); /* Write Command Byte */
  mouse_wait(1);
  sys_outb(0x60, status);

  mouse_write(0xF6);   /* Set Defaults */
  mouse_read();        /* ACK */
  
  mouse_write(0xF4);   /* Enable Packet Streaming */
  mouse_read();        /* ACK */

  if (sys_irq_subscribe(12) != 0) {
    __asm__ volatile("mov $2, %%eax; int $0x80" ::: "eax");
  }

  uint8_t mouse_cycle = 0;
  int8_t mouse_byte[3];

  message_t msg;
  while (1) {
    if (sys_recv(&msg) == 0 && msg.type == MSG_HARDWARE_IRQ) {
      if (msg.data1 != 12) continue; /* Sadece fare kesmelerini isle */

      uint8_t b = (uint8_t)(msg.data2 & 0xFF);
      if (mouse_cycle == 0 && (b & 0x08u) == 0u) {
        continue;
      }

      mouse_byte[mouse_cycle++] = (int8_t)b;

      if (mouse_cycle == 3) {
        mouse_cycle = 0;

        /* Packet parsing */
        if ((mouse_byte[0] & 0x08u) == 0u) continue;
        if ((mouse_byte[0] & 0x80u) || (mouse_byte[0] & 0x40u)) continue;

        int32_t dx = (int32_t)mouse_byte[1];
        int32_t dy = (int32_t)mouse_byte[2];

        /* Sign extension */
        if (mouse_byte[0] & 0x10) dx |= 0xFFFFFF00;
        if (mouse_byte[0] & 0x20) dy |= 0xFFFFFF00;

        /* PS/2 Mouse dy is inverted */
        int32_t nx = (int32_t)mouse_x + dx;
        int32_t ny = (int32_t)mouse_y - dy;

        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (nx >= (int32_t)screen_w) nx = (int32_t)screen_w - 1;
        if (ny >= (int32_t)screen_h) ny = (int32_t)screen_h - 1;

        mouse_x = (uint32_t)nx;
        mouse_y = (uint32_t)ny;

        /* WM'ye fare olayi gonder (buton durumu data1 ust byte'inda) */
        message_t wm_msg;
        uint8_t buttons = mouse_byte[0] & 0x07;
        wm_msg.type = IPC_MSG_MOUSE_EVENT;
        wm_msg.data1 = ((uint32_t)buttons << 24) | (mouse_x & 0x00FFFFFF);
        wm_msg.data2 = mouse_y;
        (void)sys_send(IPC_TASK_WM, &wm_msg);
      }
    }
  }
}
