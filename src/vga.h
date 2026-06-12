/*
 * Gummy OS - VGA Metin Modu Surucu Baslik Dosyasi
 *
 * VGA metin modu (80x25) icin renk tanimlari ve fonksiyon prototipleri.
 * Donanim tabanlı Memory-Mapped I/O kullanir (0xB8000).
 */

#ifndef VGA_H
#define VGA_H

#include <stdint.h>

/* ============================================================ */
/*                  VGA RENK KODLARI                            */
/* ============================================================ */

/*
 * VGA standart 16 renk paleti.
 * Her renk 4 bit ile temsil edilir (0x0 - 0xF).
 * Hem on plan (yazi) hem arka plan rengi olarak kullanilabilir.
 */
typedef enum {
  VGA_BLACK = 0x0,         /* Siyah         */
  VGA_BLUE = 0x1,          /* Mavi           */
  VGA_GREEN = 0x2,         /* Yesil          */
  VGA_CYAN = 0x3,          /* Camgobegi      */
  VGA_RED = 0x4,           /* Kirmizi        */
  VGA_MAGENTA = 0x5,       /* Eflatun        */
  VGA_BROWN = 0x6,         /* Kahverengi     */
  VGA_LIGHT_GRAY = 0x7,    /* Acik Gri       */
  VGA_DARK_GRAY = 0x8,     /* Koyu Gri       */
  VGA_LIGHT_BLUE = 0x9,    /* Acik Mavi      */
  VGA_LIGHT_GREEN = 0xA,   /* Acik Yesil     */
  VGA_LIGHT_CYAN = 0xB,    /* Acik Camgobegi */
  VGA_LIGHT_RED = 0xC,     /* Acik Kirmizi   */
  VGA_LIGHT_MAGENTA = 0xD, /* Acik Eflatun   */
  VGA_YELLOW = 0xE,        /* Sari           */
  VGA_WHITE = 0xF          /* Beyaz          */
} vga_color_t;

/* ============================================================ */
/*                  EKRAN SABITLERI                              */
/* ============================================================ */

#define VGA_WIDTH 80  /* Sutun sayisi */
#define VGA_HEIGHT 25 /* Satir sayisi */

/* ============================================================ */
/*                  YARDIMCI MAKROLAR                           */
/* ============================================================ */

/*
 * Renk byte'i olustur: ust 4 bit arkaplan, alt 4 bit onplan.
 * Ornek: VGA_MAKE_COLOR(VGA_WHITE, VGA_BLUE)
 *        = beyaz yazi, mavi arkaplan
 */
#define VGA_MAKE_COLOR(fg, bg) ((uint8_t)((bg) << 4 | (fg)))

/* Linear framebuffer bilgisi (VBE modundan) */
extern uint32_t g_fb_addr;
extern uint32_t g_fb_pitch;
extern uint32_t g_fb_width;
extern uint32_t g_fb_height;
extern uint8_t g_fb_bpp;
extern uint8_t g_fb_type;

/* VGA metin tamponu - WM tarafindan okunabilir */
extern uint16_t g_vga_text_buffer[];

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/*
 * vga_init - VGA suruculerini baslatir.
 * Ekrani siyah arkaplan + acik gri yazi rengiyle temizler
 * ve imleci sol ust koseye (0,0) sifirlar.
 */
void vga_init(void);

/*
 * vga_clear - Ekrani belirtilen renkle temizler.
 * Tum 80x25 hucreyi bosluk karakteri ile doldurur
 * ve imleci (0,0)'a sifirlar.
 *
 * color: VGA_MAKE_COLOR() ile olusturulmus renk byte'i
 */
void vga_clear(uint8_t color);

/*
 * vga_putchar - Ekrana tek bir karakter yazar.
 * '\n' karakteri imleci bir alt satirin basina tasir.
 * Ekranin sonuna ulasildiginda satirlar yukari kaydirilir (scroll).
 *
 * c    : Yazilacak ASCII karakter
 * color: VGA_MAKE_COLOR() ile olusturulmus renk byte'i
 */
void vga_putchar(char c, uint8_t color);

/*
 * vga_print - Ekrana bir string yazar.
 * Null-terminated string'in her karakterini sirayla yazar.
 * '\n' destegi vardir.
 *
 * str  : Yazilacak null-terminated string
 * color: VGA_MAKE_COLOR() ile olusturulmus renk byte'i
 */
void vga_print(const char *str, uint8_t color);

/*
 * vga_print_hex - 32-bit tamsayiyi hex formatinda ekrana yazar.
 * Ornek: 0x001FFFFF seklinde, her zaman 8 haneli gosterir.
 * "0x" on eki otomatik eklenir.
 *
 * value: Yazilacak 32-bit isaretsiz tamsayi
 * color: VGA_MAKE_COLOR() ile olusturulmus renk byte'i
 */
void vga_print_hex(uint32_t value, uint8_t color);

/*
 * vga_print_num - 32-bit tamsayiyi ondalik (decimal) formatinda yazar.
 * Ornek: 131072 seklinde, bastaki sifirlar gosterilmez.
 * Deger 0 ise tek bir '0' yazdirır.
 *
 * value: Yazilacak 32-bit isaretsiz tamsayi
 * color: VGA_MAKE_COLOR() ile olusturulmus renk byte'i
 */
void vga_print_num(uint32_t value, uint8_t color);

#endif /* VGA_H */
