/*
 * Gummy OS - VGA Metin Modu Surucu Uygulamasi
 *
 * VGA metin bellegine (0xB8000) dogrudan yazarak ekran ciktisi saglar.
 * Memory-Mapped I/O kullanir: her karakter bellekte 2 byte yer kaplar.
 *
 * Bellek Yapisi (her hucre = 2 byte):
 *   Byte 0: ASCII karakter kodu
 *   Byte 1: Renk byte'i [arkaplan:4 bit | onplan:4 bit]
 *
 * Toplam bellek: 80 x 25 x 2 = 4000 byte
 */

#include "vga.h"
#include "gfx.h"

/* VGA renklerini 32-bit ARGB renklere dönüştüren tablo */
static const uint32_t vga_to_gfx_color[16] = {
    GFX_COLOR(0, 0, 0),       // 0: Siyah
    GFX_COLOR(0, 0, 170),     // 1: Mavi
    GFX_COLOR(0, 170, 0),     // 2: Yesil
    GFX_COLOR(0, 170, 170),   // 3: Camgobegi
    GFX_COLOR(170, 0, 0),     // 4: Kirmizi
    GFX_COLOR(170, 0, 170),   // 5: Eflatun
    GFX_COLOR(170, 85, 0),    // 6: Kahverengi
    GFX_COLOR(170, 170, 170), // 7: Acik Gri
    GFX_COLOR(85, 85, 85),    // 8: Koyu Gri
    GFX_COLOR(85, 85, 255),   // 9: Acik Mavi
    GFX_COLOR(85, 255, 85),   // A: Acik Yesil
    GFX_COLOR(85, 255, 255),  // B: Acik Camgobegi
    GFX_COLOR(255, 85, 85),   // C: Acik Kirmizi
    GFX_COLOR(255, 85, 255),  // D: Acik Eflatun
    GFX_COLOR(255, 255, 85),  // E: Sari
    GFX_COLOR(255, 255, 255)  // F: Beyaz
};

/* ============================================================ */
/*                  VGA BELLEK ADRESI                            */
/* ============================================================ */

/*
 * 0xB8000: VGA metin modu belleginin fiziksel baslangic adresi.
 * Eger sistem grafik modundaysa (g_fb_addr != 0), o zaman RAM uzerinde 
 * sanal bir tampon bellek kullaniriz ki VBE modundayken 0xB8000 okunmasi 
 * donanim hatalarina yol acmasin.
 */
uint16_t g_vga_text_buffer[VGA_WIDTH * VGA_HEIGHT] __attribute__((aligned(4096)));
static uint16_t *vga_buffer_ptr = (uint16_t *)0xB8000;

/* ============================================================ */
/*                  IMLEÇ KONUMU (Global State)                 */
/* ============================================================ */

/* Imlecin bulundugu sutun (0 - 79) */
static uint32_t cursor_col = 0;

/* Imlecin bulundugu satir (0 - 24) */
static uint32_t cursor_row = 0;

/* ============================================================ */
/*             DAHILI YARDIMCI FONKSIYONLAR                     */
/* ============================================================ */

/*
 * VGA karakter girdisi olustur:
 *   Alt  8 bit = ASCII karakter
 *   Ust  8 bit = Renk byte'i
 */
static inline uint16_t vga_entry(char c, uint8_t color) {
  return (uint16_t)(unsigned char)c | ((uint16_t)color << 8);
}

/*
 * Ekrani bir satir yukari kaydir (scroll).
 * En ust satir silinir, en alt satir bosaltilir.
 * Ekranin sonuna ulasildiginda otomatik olarak cagirilir.
 */
static void vga_scroll(uint8_t color) {
  const uint32_t row_words = VGA_WIDTH / 2;
  const uint32_t rows_to_copy = VGA_HEIGHT - 1;
  const uint32_t copy_words = row_words * rows_to_copy;

  /* 32-bit (4 byte) isaretci: bir islemde 2 karakter (2 uint16_t) tasir */
  uint32_t *vga_buffer_ptr32 = (uint32_t *)vga_buffer_ptr;
  const uint32_t row_words32 = VGA_WIDTH / 2;

  /* 2 karakterlik 32-bit bloklarla ilerle: scroll yolundaki maliyeti azalt. */
  for (uint32_t i = 0; i < copy_words; i++) {
    vga_buffer_ptr32[i] = vga_buffer_ptr32[i + row_words32];
  }

  /* En alt satiri bosluk karakteri ile temizle */
  uint32_t last_row = (VGA_HEIGHT - 1) * VGA_WIDTH;
  for (uint32_t col = 0; col < VGA_WIDTH; col++) {
    vga_buffer_ptr[last_row + col] = vga_entry(' ', color);
  }
}

/* VGA Belleğini GFX Back-Buffer'a Render Eden Fonksiyon */
static void vga_flush_gfx(void) {
  if (g_fb_addr == 0) return; /* Sadece grafik modunda calisir */
  if (g_wm_active) return;   /* WM aktifse back-buffer'a dokunma */
  
  gfx_clear_screen(GFX_BLACK);

  for (uint32_t row = 0; row < VGA_HEIGHT; row++) {
    for (uint32_t col = 0; col < VGA_WIDTH; col++) {
      uint32_t offset = row * VGA_WIDTH + col;
      uint16_t entry = vga_buffer_ptr[offset];
      char c = (char)(entry & 0xFF);
      uint8_t color_byte = (uint8_t)(entry >> 8);
      
      uint32_t fg = vga_to_gfx_color[color_byte & 0x0F];
      uint32_t bg = vga_to_gfx_color[(color_byte >> 4) & 0x0F];

      gfx_draw_char(col * 8, row * 8, c, fg, bg);
    }
  }

  /* İmleci Çiz (Kare blok şeklinde) */
  gfx_draw_rect(cursor_col * 8, cursor_row * 8, 8, 8, GFX_COLOR(200, 200, 200));

  gfx_swap_buffers();
}

/* ============================================================ */
/*                  GENEL API FONKSIYONLARI                     */
/* ============================================================ */

/*
 * vga_init - VGA suruculerini baslatir.
 * Varsayilan renk: Acik gri yazi, siyah arkaplan.
 */
void vga_init(void) {
  if (g_fb_addr != 0) {
    vga_buffer_ptr = g_vga_text_buffer;
  } else {
    vga_buffer_ptr = (uint16_t *)0xB8000;
  }

  cursor_col = 0;
  cursor_row = 0;
  vga_clear(VGA_MAKE_COLOR(VGA_LIGHT_GRAY, VGA_BLACK));
}

/*
 * vga_clear - Ekrani belirtilen renkle temizler.
 * Tum 80x25 = 2000 hucreyi bosluk ile doldurur.
 */
void vga_clear(uint8_t color) {
  for (uint32_t i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
    vga_buffer_ptr[i] = vga_entry(' ', color);
  }
  /* Imleci sol ust koseye sifirla */
  cursor_col = 0;
  cursor_row = 0;
  vga_flush_gfx();
}

/*
 * vga_putchar - Ekrana tek bir karakter yazar.
 *
 * Ozel durumlar:
 *   '\n' -> Bir alt satirin basina git
 *   Satir sonu (col >= 80) -> Otomatik alt satira gec
 *   Ekran sonu (row >= 25) -> Yukari kaydir (scroll)
 */
void vga_putchar(char c, uint8_t color) {
  /* Yeni satir karakteri: imleci alt satirin basina al */
  if (c == '\n') {
    cursor_col = 0;
    cursor_row++;
  } else if (c == '\b') {
    if (cursor_col > 0) {
      uint32_t offset;
      uint8_t cell_color;

      cursor_col--;
      offset = cursor_row * VGA_WIDTH + cursor_col;
      cell_color = (uint8_t)(vga_buffer_ptr[offset] >> 8);
      vga_buffer_ptr[offset] = vga_entry(' ', cell_color);
    }
  } else {
    /* Karakteri VGA bellegine yaz */
    uint32_t offset = cursor_row * VGA_WIDTH + cursor_col;
    vga_buffer_ptr[offset] = vga_entry(c, color);
    cursor_col++;

    /* Satir sonuna ulastiysa, alt satira gec */
    if (cursor_col >= VGA_WIDTH) {
      cursor_col = 0;
      cursor_row++;
    }
  }

  /* Ekranin sonuna ulastiysa, yukari kaydir */
  if (cursor_row >= VGA_HEIGHT) {
    vga_scroll(color);
    cursor_row = VGA_HEIGHT - 1;
  }
  
  vga_flush_gfx();
}

/*
 * vga_print - Null-terminated string'i ekrana yazar.
 * Her karakteri sirayla vga_putchar'a gonderir.
 */
void vga_print(const char *str, uint8_t color) {
  for (uint32_t i = 0; str[i] != '\0'; i++) {
    vga_putchar(str[i], color);
  }
}

/*
 * vga_print_hex - 32-bit degeri hexadecimal olarak yazar.
 * Her zaman "0x" on eki + 8 hex hanesi gosterir.
 * Ornek: 0x001FFFFF
 */
void vga_print_hex(uint32_t value, uint8_t color) {
  /* Hex karakter tablosu */
  static const char hex_chars[] = "0123456789ABCDEF";

  /* "0x" on eki yaz */
  vga_print("0x", color);

  /* 8 hex hanesi yaz (en yuksek anlamli basamaktan basla) */
  for (int i = 28; i >= 0; i -= 4) {
    vga_putchar(hex_chars[(value >> i) & 0xF], color);
  }
}

/*
 * vga_print_num - 32-bit degeri ondalik (decimal) olarak yazar.
 * Bastaki sifirlar gosterilmez.
 * uint32_t max: 4,294,967,295 (10 hane)
 */
void vga_print_num(uint32_t value, uint8_t color) {
  /* Ozel durum: deger sifirsa dogrudan '0' yaz */
  if (value == 0) {
    vga_putchar('0', color);
    return;
  }

  /* Rakamlari ters sirada bir buffer'a yaz, sonra duz sirada bas */
  char buf[10]; /* uint32_t max 10 haneli olabilir */
  int count = 0;

  while (value > 0) {
    buf[count++] = '0' + (value % 10); /* Son rakami al     */
    value /= 10;                       /* Bir basamak kaydir */
  }

  /* Ters siradaki buffer'i duz sirada ekrana yaz */
  for (int i = count - 1; i >= 0; i--) {
    vga_putchar(buf[i], color);
  }
}
