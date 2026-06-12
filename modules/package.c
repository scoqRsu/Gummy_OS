#include "../src/gummy_api.h"
#include "../src/ipc.h"

/* Syscall wrappers */
static void sys_print(const char *str, unsigned int color) {
  __asm__ volatile(
      "mov $1, %%eax\n"
      "mov %0, %%ebx\n"
      "mov %1, %%ecx\n"
      "int $0x80\n"
      :
      : "r"(str), "r"(color)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
}

static unsigned int sys_get_vbe_info(vbe_info_t *info) {
  unsigned int ret;
  __asm__ volatile(
      "mov $17, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(info)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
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

/* Basit hex yazici */
static void hex32(char *buf, uint32_t val) {
  static const char *hex = "0123456789ABCDEF";
  buf[0] = '0';
  buf[1] = 'x';
  for (int i = 0; i < 8; i++) {
    uint32_t shift = 28u - (uint32_t)(i * 4);
    buf[2 + i] = hex[(val >> shift) & 0xFu];
  }
  buf[10] = '\0';
}

/* Basit pixel ve dikdortgen cizim yardimcilari */
static void draw_rect(uint8_t *fb_base,
                      uint32_t pitch,
                      uint32_t fb_width,
                      uint32_t fb_height,
                      uint32_t x,
                      uint32_t y,
                      uint32_t w,
                      uint32_t h,
                      uint32_t color) {
  if (!fb_base || pitch == 0u)
    return;

  if (x >= fb_width || y >= fb_height)
    return;

  if (x + w > fb_width)
    w = fb_width - x;
  if (y + h > fb_height)
    h = fb_height - y;

  for (uint32_t row = 0; row < h; row++) {
    uint32_t yy = y + row;
    uint32_t *row_ptr = (uint32_t *)(fb_base + yy * pitch);
    uint32_t start = x;
    uint32_t end = x + w;
    for (uint32_t xx = start; xx < end; xx++) {
      row_ptr[xx] = color;
    }
  }
}

void _start(void) {
  vbe_info_t info;
  char buf[32];
  const unsigned int COL = 0x0A; /* yesil */
  const unsigned int COL_ERR = 0x0C; /* kirmizi */

  sys_print("[compositor] basladi\n", COL);

  if (sys_get_vbe_info(&info) != 0u) {
    sys_print("[compositor] sys_get_vbe_info hata\n", COL_ERR);
    sys_exit();
  }

  if (info.phys_base == 0u) {
    sys_print("[compositor] phys_base=0, framebuffer yok!\n", COL_ERR);
    sys_print("[compositor] QEMU'yu -vga std ile baslatin.\n", COL_ERR);
    sys_exit();
    return;
  }

  if (info.bpp != 32u) {
    sys_print("[compositor] bpp!=32\n", COL_ERR);
    sys_exit();
    return;
  }

  uint8_t *fb = (uint8_t *)(info.phys_base);

  sys_print("[compositor] fb=", COL);
  hex32(buf, info.phys_base);
  sys_print(buf, COL);
  sys_print(" pitch=", COL);
  hex32(buf, info.pitch);
  sys_print(buf, COL);
  sys_print(" size=", COL);
  hex32(buf, info.width);
  sys_print(buf, COL);
  sys_print("x", COL);
  hex32(buf, info.height);
  sys_print(buf, COL);
  sys_print(" bpp=32\n", COL);

  /* Tek piksel testi: sol ust koseye kirmizi piksel yaz.
   * Eger bu satir Page Fault uretirse tum ekrani boyamamis oluruz. */
  {
    volatile uint32_t *test_pixel = (volatile uint32_t *)fb;
    *test_pixel = 0x00FF0000u; /* kirmizi (ARGB) */
  }
  sys_print("[compositor] piksel testi OK\n", COL);

  /* Masaustu arka plan (koyu gri/lacivert ton) */
  const uint32_t COLOR_BG = 0xFF2C3E50u;
  draw_rect(fb, info.pitch, info.width, info.height, 0u, 0u, info.width,
            info.height, COLOR_BG);

  /* Alt kisimda 40px yuksekliginde yariseffaf siyah gorev cubugu */
  const uint32_t TASKBAR_H = 40u;
  const uint32_t COLOR_TASKBAR = 0x88000000u;
  if (info.height > TASKBAR_H) {
    draw_rect(fb, info.pitch, info.width, info.height, 0u,
              info.height - TASKBAR_H, info.width, TASKBAR_H, COLOR_TASKBAR);
  }

  /* Orta pencere: beyaz govde + gri baslik cubugu */
  const uint32_t WIN_W = 320u;
  const uint32_t WIN_H = 200u;
  const uint32_t TITLE_H = 28u;
  const uint32_t COLOR_WIN_BODY = 0xFFFFFFFFu;
  const uint32_t COLOR_WIN_TITLE = 0xFFBDC3C7u;

  uint32_t win_x = (info.width > WIN_W) ? ((info.width - WIN_W) / 2u) : 0u;
  uint32_t win_y = (info.height > WIN_H + TASKBAR_H)
                       ? ((info.height - TASKBAR_H - WIN_H) / 2u)
                       : 0u;

  draw_rect(fb, info.pitch, info.width, info.height, win_x, win_y, WIN_W,
            WIN_H, COLOR_WIN_BODY);
  draw_rect(fb, info.pitch, info.width, info.height, win_x, win_y, WIN_W,
            (TITLE_H < WIN_H) ? TITLE_H : WIN_H, COLOR_WIN_TITLE);

  /* Calismaya devam et: mesaj bekle, scheduler bloklasin */
  message_t msg;
  while (1) {
    (void)sys_recv(&msg);
  }
}
