#include "gfx.h"
#include "font8x8.h"

/* GFX motorunun hazir olup olmadigi */
static int gfx_initialized = 0;

/* Maksimum 1024x768 çözünürlük için Back Buffer (~3 MB) */
uint32_t g_back_buffer[MAX_WIDTH * MAX_HEIGHT] __attribute__((aligned(4096)));

/* Fare koordinatlari */

/* Fare koordinatlari */
uint32_t g_mouse_x = MAX_WIDTH / 2;
uint32_t g_mouse_y = MAX_HEIGHT / 2;

/* WM aktif bayragi */
int g_wm_active = 0;

void gfx_init(void) {
  /* Sadece 32-bpp destegi var olarak basliyoruz. */
  if (g_fb_addr != 0 && g_fb_width != 0 && g_fb_height != 0 && g_fb_bpp == 32) {
    if (g_fb_width <= MAX_WIDTH && g_fb_height <= MAX_HEIGHT) {
      gfx_initialized = 1;
      gfx_clear_screen(GFX_BLACK);
      gfx_swap_buffers();
    } else {
      gfx_initialized = 0;
    }
  } else {
    gfx_initialized = 0;
  }
}

void gfx_put_pixel(uint32_t x, uint32_t y, uint32_t color) {
  if (!gfx_initialized)
    return;
  if (x >= g_fb_width || y >= g_fb_height)
    return;

  /* Doğrudan arka belleğe yaz (Back Buffer) */
  g_back_buffer[y * g_fb_width + x] = color;
}

void gfx_swap_buffers(void) {
  if (!gfx_initialized)
    return;

  uint8_t *lfb_bytes = (uint8_t *)g_fb_addr;
  uint32_t *src = g_back_buffer;

  /* Sadece toplu kopyalama — dallanmasiz (Imlec artik WM'de cizilecek) */
  for (uint32_t y = 0; y < g_fb_height; y++) {
    uint32_t *dst = (uint32_t *)(lfb_bytes + y * g_fb_pitch);
    uint32_t *row = src + y * g_fb_width;
    for (uint32_t x = 0; x < g_fb_width; x++)
      dst[x] = row[x];
  }
}

void gfx_draw_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                   uint32_t color) {
  if (!gfx_initialized)
    return;

  for (uint32_t row = 0; row < height; row++) {
    for (uint32_t col = 0; col < width; col++) {
      gfx_put_pixel(x + col, y + row, color);
    }
  }
}

void gfx_clear_screen(uint32_t color) {
  if (!gfx_initialized)
    return;

  for (uint32_t i = 0; i < g_fb_width * g_fb_height; i++) {
    g_back_buffer[i] = color;
  }
}

void gfx_draw_char(uint32_t x, uint32_t y, char c, uint32_t fg_color, uint32_t bg_color) {
  if (!gfx_initialized) return;

  /* ASCII karakterleri disindakileri gosterme */
  uint8_t idx = (uint8_t)c;
  if (idx > 127) idx = 0;

  uint8_t *glyph = (uint8_t *)font8x8_basic[idx];
  
  for (uint32_t row = 0; row < 8; row++) {
    for (uint32_t col = 0; col < 8; col++) {
      /* font8x8 bitleri genelde saga dogru kayar */
      if (glyph[row] & (1 << col)) {
        gfx_put_pixel(x + col, y + row, fg_color);
      } else {
        gfx_put_pixel(x + col, y + row, bg_color);
      }
    }
  }
}

void gfx_print(uint32_t x, uint32_t y, const char *str, uint32_t fg_color, uint32_t bg_color) {
  uint32_t cx = x;
  uint32_t cy = y;
  
  for (int i = 0; str[i] != '\0'; i++) {
    if (str[i] == '\n') {
      cx = x;
      cy += 8;
    } else {
      gfx_draw_char(cx, cy, str[i], fg_color, bg_color);
      cx += 8;
      if (cx + 8 > g_fb_width) {
        cx = x;
        cy += 8;
      }
    }
  }
}
