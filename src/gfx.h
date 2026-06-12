#ifndef GFX_H
#define GFX_H

#include <stdint.h>

/* Maksimum 1024x768 çözünürlük için Back Buffer (~3 MB) */
#define MAX_WIDTH 1024
#define MAX_HEIGHT 768
extern uint32_t g_back_buffer[MAX_WIDTH * MAX_HEIGHT];

/* RGB makrosu: Multiboot 32-bit renk (XRGB) formati */
#define GFX_COLOR(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

/* Fare imleci global koordinatlari */
extern uint32_t g_mouse_x;
extern uint32_t g_mouse_y;

/* WM aktif oldugunda VGA metin motoru back-buffer'a dokunmaz */
extern int g_wm_active;

/* Temel cizim fonksiyonlari */
#define GFX_RED   GFX_COLOR(255, 0, 0)
#define GFX_GREEN GFX_COLOR(0, 255, 0)
#define GFX_BLUE  GFX_COLOR(0, 0, 255)
#define GFX_WHITE GFX_COLOR(255, 255, 255)
#define GFX_BLACK GFX_COLOR(0, 0, 0)

/* VBE Framebuffer global degiskenleri (kernel.c'den) */
extern uint32_t g_fb_addr;
extern uint32_t g_fb_pitch;
extern uint32_t g_fb_width;
extern uint32_t g_fb_height;
extern uint8_t g_fb_bpp;
extern uint8_t g_fb_type;

void gfx_init(void);
void gfx_put_pixel(uint32_t x, uint32_t y, uint32_t color);
void gfx_draw_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color);
void gfx_clear_screen(uint32_t color);
void gfx_swap_buffers(void);
void gfx_draw_char(uint32_t x, uint32_t y, char c, uint32_t fg_color, uint32_t bg_color);
void gfx_print(uint32_t x, uint32_t y, const char *str, uint32_t fg_color, uint32_t bg_color);

#endif /* GFX_H */
