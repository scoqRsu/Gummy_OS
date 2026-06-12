/*
 * Gummy OS - Ring 3 PS/2 Klavye Surucusu (Turkce Q)
 *
 * Standart C kutuphanesi kullanilmaz.
 * Cekirdek ile iletisim sadece int 0x80 syscall ABI uzerindendir.
 */

#include "../src/ipc.h"

#define SYS_EXIT 2
#define SYS_SEND 3
#define SYS_RECV 4
#define SYS_IRQ_SUBSCRIBE 7

/* Set 1 make code -> Turkce Q karakter haritasi (CP437 icin ASCII'ye indirgenmis) */
static const char trq_map[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8',
    [0x0A] = '9', [0x0B] = '0', [0x0C] = '*', [0x0D] = '-',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y', [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p', [0x1A] = 'g', [0x1B] = 'u',
    [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f',
    [0x22] = 'g', [0x23] = 'h', [0x24] = 'j', [0x25] = 'k',
    [0x26] = 'l', [0x27] = 's', [0x28] = 'i', [0x29] = '"',
    [0x2B] = ',',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v',
    [0x30] = 'b', [0x31] = 'n', [0x32] = 'm', [0x33] = 'o',
    [0x34] = 'c', [0x35] = '.',
    [0x39] = ' '
};

static const char trq_shift_map[128] = {
    [0x02] = '!', [0x03] = '\'', [0x04] = '^', [0x05] = '+',
    [0x06] = '%', [0x07] = '&', [0x08] = '/', [0x09] = '(',
    [0x0A] = ')', [0x0B] = '=', [0x0C] = '?', [0x0D] = '_',
    [0x29] = '"', [0x2B] = ';', [0x35] = ':'
};

/* Turkce Q Alt/AltGr kombinasyonlarinin ASCII'ye sigan alt kumesi */
static const char trq_alt_map[128] = {
    [0x04] = '#', [0x05] = '$', [0x08] = '{', [0x09] = '[',
    [0x0A] = ']', [0x0B] = '}', [0x0C] = '\\', [0x0D] = '|',
    [0x10] = '@', [0x1A] = '~'
};

static unsigned int is_shift_pressed = 0;
static unsigned int is_caps_lock_on = 0;
static unsigned int is_alt_pressed = 0;
static unsigned int has_e0_prefix = 0;

static int is_alpha_char(char c) {
  return (c >= 'a' && c <= 'z');
}

static char to_upper_ascii(char c) {
  if (is_alpha_char(c)) {
    return (char)(c - ('a' - 'A'));
  }

  return c;
}

static char translate_scancode(unsigned int scancode) {
  char out = trq_map[scancode];

  if (out == '\0') {
    return '\0';
  }

  if (is_alt_pressed != 0u && trq_alt_map[scancode] != '\0') {
    return trq_alt_map[scancode];
  }

  if (is_alpha_char(out)) {
    if ((is_shift_pressed ^ is_caps_lock_on) != 0u) {
      return to_upper_ascii(out);
    }

    return out;
  }

  if (is_shift_pressed != 0u && trq_shift_map[scancode] != '\0') {
    return trq_shift_map[scancode];
  }

  return out;
}

static void sys_exit(void) {
  __asm__ volatile(
      "mov $2, %%eax\n"
      "int $0x80\n"
      :
      :
  : "eax", "ebx", "ecx", "edx", "memory", "cc");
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
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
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
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_irq_subscribe(unsigned int irq_num) {
  unsigned int ret;
  __asm__ volatile(
      "mov $7, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(irq_num)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

void _start(void) {
  message_t msg;
  message_t shell_msg;

  if (sys_irq_subscribe(1) != 0) {
    sys_exit();
  }

  while (1) {
    if (sys_recv(&msg) != 0) {
      continue;
    }

    if (msg.type != MSG_HARDWARE_IRQ) {
      continue;
    }

    {
      unsigned int scancode = msg.data2 & 0xFFu;
      unsigned int is_extended = has_e0_prefix;
      unsigned int is_break_code;
      unsigned int base_scancode;
      char out;

      if (scancode == 0xE0u) {
        has_e0_prefix = 1;
        continue;
      }

      has_e0_prefix = 0;
      is_break_code = (scancode & 0x80u) != 0u;
      base_scancode = scancode & 0x7Fu;

      if (base_scancode == 0x38u) {
        is_alt_pressed = (is_break_code == 0u) ? 1u : 0u;
        continue;
      }

      if (is_extended != 0u) {
        continue;
      }

      if (is_break_code != 0u) {
        if (base_scancode == 0x2Au || base_scancode == 0x36u) {
          is_shift_pressed = 0;
        }
        continue;
      }

      if (base_scancode == 0x2Au || base_scancode == 0x36u) {
        is_shift_pressed = 1;
        continue;
      }

      if (base_scancode == 0x3Au) {
        is_caps_lock_on ^= 1u;
        continue;
      }

      if (base_scancode == 0x0Eu) {
        shell_msg.type = MSG_KEYPRESS;
        shell_msg.data1 = (uint32_t)'\b';
        shell_msg.data2 = base_scancode;
        (void)sys_send(IPC_TASK_WM, &shell_msg);
        continue;
      }

      out = translate_scancode(base_scancode);
      if (out != '\0') {
        shell_msg.type = MSG_KEYPRESS;
        shell_msg.data1 = (uint32_t)(unsigned char)out;
        shell_msg.data2 = base_scancode;
        (void)sys_send(IPC_TASK_WM, &shell_msg);
      }
    }
  }
}
