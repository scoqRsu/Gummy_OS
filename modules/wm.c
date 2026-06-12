/*
 * Gummy OS - Gummy Window Manager (GWM) Faz 2
 *
 * Dinamik pencereler, Z-Order, Görev Çubuğu ve IPC çizim API'si.
 */

#include "../src/ipc.h"
#include "../src/font8x8.h"
#include <stdint.h>

#define SYS_SEND 3
#define SYS_RECV 4
#define SYS_GET_VBE_INFO 17
#define SYS_GET_TICKS 23
#define SYS_GFX_SWAP 25
#define SYS_KILL_TASK 11
#define SYS_EXEC 13

/* Renkler */
#define COL_DESKTOP   0x001E3A8A
#define COL_TASKBAR   0x00111827
#define COL_TASK_TXT  0x009CA3AF
#define COL_TITLE_ACT 0x002563EB
#define COL_TITLE_INA 0x004B5563
#define COL_TITLE_TXT 0x00FFFFFF
#define COL_CLOSE_BG  0x00EF4444
#define COL_WIN_BG    0x000D1117
#define COL_WIN_BRD   0x00374151
#define COL_LOGO_TXT  0x0060A5FA

/* Ekran */
static uint32_t *bb;
static uint16_t *vga_buf;
static uint32_t scr_w, scr_h;

/* VGA boyutları */
#define VGA_COLS 80
#define VGA_ROWS 25

/* Pencere Yapisi */
#define MAX_WINDOWS 5
#define MAX_WIN_W 400
#define MAX_WIN_H 300

typedef struct {
  int active;
  int type; // 1 = Terminal (VGA), 0 = Normal Bitmap
  uint32_t task_id;
  char title[16];
  uint32_t x, y, w, h;
  uint32_t bg_color;
  uint32_t canvas[MAX_WIN_W * MAX_WIN_H];
} window_t;

static window_t windows[MAX_WINDOWS];
static int z_order[MAX_WINDOWS]; // Index 0 is bottom, index MAX_WINDOWS-1 is top
static int num_windows = 0;

static uint32_t title_h = 28;

/* Fare ve surukleme */
static uint32_t mouse_x, mouse_y;
static int mouse_left = 0;
static int dragging = 0;
static int drag_win_id = -1;
static int32_t drag_ox, drag_oy;
static int resizing = 0;
static int resize_win_id = -1;

static int start_menu_open = 0;

static const uint32_t vga_col[16] = {
    0x00000000, 0x000000AA, 0x0000AA00, 0x0000AAAA,
    0x00AA0000, 0x00AA00AA, 0x00AA5500, 0x00AAAAAA,
    0x00555555, 0x005555FF, 0x0055FF55, 0x0055FFFF,
    0x00FF5555, 0x00FF55FF, 0x00FFFF55, 0x00FFFFFF
};

typedef struct {
  uint32_t phys_base, pitch, width, height;
  uint8_t bpp, type, reserved[2];
} vbe_info_t;

static void sys_get_vbe_info(vbe_info_t *info) {
  __asm__ volatile("mov $17, %%eax; mov %0, %%ebx; int $0x80" : : "r"(info) : "eax","ebx","ecx","edx","memory");
}
static uint32_t sys_recv(message_t *msg) {
  uint32_t ret;
  __asm__ volatile("mov $4, %%eax; mov %1, %%ebx; int $0x80; mov %%eax, %0" : "=r"(ret) : "r"(msg) : "eax","ebx","ecx","edx","memory");
  return ret;
}
static uint32_t sys_send(uint32_t target, message_t *msg) {
  uint32_t ret;
  __asm__ volatile("mov $3, %%eax; mov %1, %%ebx; mov %2, %%ecx; int $0x80; mov %%eax, %0" : "=r"(ret) : "r"(target), "r"(msg) : "eax","ebx","ecx","edx","memory");
  return ret;
}
static void sys_gfx_swap(void) {
  __asm__ volatile("mov $25, %%eax; int $0x80" ::: "eax","ebx","ecx","edx");
}
static void sys_kill(uint32_t task_id) {
  __asm__ volatile("mov $11, %%eax; mov %0, %%ebx; int $0x80" : : "r"(task_id) : "eax","ebx","ecx","edx");
}
static int sys_exec(const char *name) {
  int ret;
  __asm__ volatile("int $0x80" : "=a"(ret) : "a"(13), "b"(name) : "memory");
  return ret;
}
static int sys_open(const char *filename) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(28), "b"(filename) : "memory");
    return ret;
}
static int sys_read(int fd, uint32_t offset, uint32_t size, uint8_t *buffer) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(29), "b"(fd), "c"(offset), "d"(size), "S"(buffer) : "memory");
    return ret;
}
static void sys_close(int fd) {
    int dummy;
    __asm__ volatile("int $0x80" : "=a"(dummy) : "a"(30), "b"(fd) : "memory");
}

/* Kopyalama yardimcisi */
static void wm_memcpy(uint8_t *dst, const uint8_t *src, uint32_t count) {
  for (uint32_t i = 0; i < count; i++) dst[i] = src[i];
}

static void fill_rect_bb(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t c) {
  for (uint32_t cy = y; cy < y + h && cy < scr_h; cy++)
    for (uint32_t cx = x; cx < x + w && cx < scr_w; cx++)
      bb[cy * scr_w + cx] = c;
}

static void draw_char_bb(uint32_t px, uint32_t py, char ch, uint32_t fg, uint32_t bg) {
  uint8_t idx = (uint8_t)ch;
  if (idx > 127) idx = 0;
  uint8_t *glyph = (uint8_t *)font8x8_basic[idx];
  for (uint32_t r = 0; r < 8; r++) {
    for (uint32_t c = 0; c < 8; c++) {
      uint32_t color = (glyph[r] & (1 << c)) ? fg : bg;
      uint32_t sx = px + c, sy = py + r;
      if (sx < scr_w && sy < scr_h && (color != bg || bg != 0)) // 0 ise transparan
        bb[sy * scr_w + sx] = color;
    }
  }
}

static void draw_str_bb(uint32_t x, uint32_t y, const char *s, uint32_t fg, uint32_t bg) {
  uint32_t cx = x;
  while (*s) {
    draw_char_bb(cx, y, *s, fg, bg);
    cx += 8;
    s++;
  }
}

static void set_focus(int win_idx) {
  if (win_idx < 0 || win_idx >= MAX_WINDOWS || !windows[win_idx].active) return;
  
  // Z-order icinde bul
  int z_pos = -1;
  for (int i = 0; i < num_windows; i++) {
    if (z_order[i] == win_idx) {
      z_pos = i;
      break;
    }
  }
  
  if (z_pos != -1) {
    // Sona (en uste) tasi
    for (int i = z_pos; i < num_windows - 1; i++) {
      z_order[i] = z_order[i + 1];
    }
    z_order[num_windows - 1] = win_idx;
  }
}

static void draw_bmp(const char *filename, int start_x, int start_y) {
    int fd = sys_open(filename);
    if (fd < 0) return;

    uint8_t header[54];
    if (sys_read(fd, 0, 54, header) != 54) {
        sys_close(fd);
        return;
    }

    if (header[0] != 'B' || header[1] != 'M') {
        sys_close(fd);
        return;
    }

    uint32_t data_offset = *(uint32_t*)&header[10];
    uint32_t width = *(uint32_t*)&header[18];
    uint32_t height = *(uint32_t*)&header[22];
    uint16_t bpp = *(uint16_t*)&header[28];

    if (bpp != 24 && bpp != 32) {
        sys_close(fd);
        return;
    }

    uint32_t row_padded = (width * (bpp / 8) + 3) & (~3u);
    
    // We can't use VLA in standard C securely without checking, but let's use a fixed max buffer or VLA
    uint8_t row_data[4096]; // 4KB is enough for 1024 width at 32bpp
    if (row_padded > 4096) {
        sys_close(fd);
        return;
    }

    int h = (int)height;
    if (h < 0) h = -h;

    for (int y = 0; y < h; y++) {
        uint32_t file_offset = data_offset + (uint32_t)y * row_padded;
        if (sys_read(fd, file_offset, row_padded, row_data) != (int)row_padded) {
            break;
        }

        int draw_y = start_y + (h - 1 - y);
        if (draw_y >= (int)scr_h || draw_y < 0) continue;

        for (uint32_t x = 0; x < width; x++) {
            int draw_x = start_x + (int)x;
            if (draw_x >= (int)scr_w || draw_x < 0) continue;

            uint32_t pixel_offset = x * (bpp / 8);
            uint8_t b = row_data[pixel_offset];
            uint8_t g = row_data[pixel_offset + 1];
            uint8_t r = row_data[pixel_offset + 2];
            
            uint32_t color = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
            bb[draw_y * scr_w + draw_x] = color;
        }
    }

    sys_close(fd);
}

static void redraw(void) {
  /* 1. Masaustu arka plani */
  fill_rect_bb(0, 0, scr_w, scr_h, COL_DESKTOP);
  // draw_bmp("WALL.BMP", 0, 0); // Kullanici istegi uzerine zorunluluk kaldirildi

  /* 2. Pencereleri Z-order'a gore ciz */
  for (int i = 0; i < num_windows; i++) {
    int w_idx = z_order[i];
    window_t *w = &windows[w_idx];
    if (!w->active) continue;

    int is_focused = (i == num_windows - 1);
    uint32_t title_color = is_focused ? COL_TITLE_ACT : COL_TITLE_INA;

    /* Cerceve */
    fill_rect_bb(w->x, w->y, w->w, w->h, COL_WIN_BRD);

    /* Baslik cubugu */
    fill_rect_bb(w->x + 2, w->y + 2, w->w - 4, title_h, title_color);
    draw_str_bb(w->x + 10, w->y + 8, w->title, COL_TITLE_TXT, title_color);

    /* Kapat butonu */
    uint32_t close_x = w->x + w->w - 26;
    uint32_t close_y = w->y + 4;
    fill_rect_bb(close_x, close_y, 22, 22, COL_CLOSE_BG);
    draw_char_bb(close_x + 7, close_y + 7, 'X', COL_TITLE_TXT, COL_CLOSE_BG);

    /* Body */
    uint32_t body_x = w->x + 2;
    uint32_t body_y = w->y + 2 + title_h;
    uint32_t body_w = w->w - 4;
    uint32_t body_h = w->h - title_h - 4;

    if (w->type == 1) {
      /* Terminal / VGA Buffer */
      fill_rect_bb(body_x, body_y, body_w, body_h, COL_WIN_BG);
      uint32_t max_cols = body_w / 8;
      uint32_t max_rows = body_h / 8;
      if (max_cols > VGA_COLS) max_cols = VGA_COLS;
      if (max_rows > VGA_ROWS) max_rows = VGA_ROWS;

      for (uint32_t row = 0; row < max_rows; row++) {
        for (uint32_t col = 0; col < max_cols; col++) {
          uint16_t entry = vga_buf[row * VGA_COLS + col];
          char c = (char)(entry & 0xFF);
          uint8_t attr = (uint8_t)(entry >> 8);
          uint32_t fg = vga_col[attr & 0x0F];
          uint32_t bg_c = vga_col[(attr >> 4) & 0x0F];
          if (bg_c == 0x00000000) bg_c = COL_WIN_BG;
          draw_char_bb(body_x + col * 8, body_y + row * 8, c, fg, bg_c);
        }
      }
    } else {
      /* Normal Bitmap Buffer */
      for (uint32_t ry = 0; ry < body_h; ry++) {
        for (uint32_t rx = 0; rx < body_w; rx++) {
          if (ry < MAX_WIN_H && rx < MAX_WIN_W) {
            uint32_t py = body_y + ry;
            uint32_t px = body_x + rx;
            if (px < scr_w && py < scr_h) {
              bb[py * scr_w + px] = w->canvas[ry * MAX_WIN_W + rx];
            }
          }
        }
      }
    }

    /* Boyutlandirma (Resize) Tutamagi (Sadece sag alt kose) */
    fill_rect_bb(w->x + w->w - 10, w->y + w->h - 10, 10, 10, 0x006B7280);
  }

  /* 3. Gorev cubugu */
  fill_rect_bb(0, scr_h - 36, scr_w, 36, COL_TASKBAR);
  draw_str_bb(12, scr_h - 26, "Gummy OS", COL_LOGO_TXT, COL_TASKBAR);
  
  int tb_x = 120;
  for (int i = 0; i < MAX_WINDOWS; i++) {
    if (windows[i].active) {
      uint32_t btn_bg = (num_windows > 0 && z_order[num_windows - 1] == i) ? 0x00374151 : 0x001F2937;
      fill_rect_bb(tb_x, scr_h - 32, 100, 28, btn_bg);
      draw_str_bb(tb_x + 12, scr_h - 24, windows[i].title, COL_TASK_TXT, btn_bg);
      tb_x += 110;
    }
  }

  /* 4. Baslat Menusu (Start Menu) */
  if (start_menu_open) {
    uint32_t sm_w = 160, sm_h = 120;
    uint32_t sm_x = 0, sm_y = scr_h - 36 - sm_h;
    fill_rect_bb(sm_x, sm_y, sm_w, sm_h, 0x001F2937);
    fill_rect_bb(sm_x, sm_y, sm_w, 2, 0x00374151); // Ust cizgi
    draw_str_bb(sm_x + 15, sm_y + 15, "> Terminal", COL_TITLE_TXT, 0x001F2937);
    draw_str_bb(sm_x + 15, sm_y + 45, "> Saat (Clock)", COL_TITLE_TXT, 0x001F2937);
  }

  /* 5. Fare Imleci (Artik WM tarafindan ciziliyor) */
  uint32_t mx = mouse_x, my = mouse_y;
  for (uint32_t dy = 0; dy < 16; dy++) {
    uint32_t py = my + dy;
    if (py >= scr_h) break;
    for (uint32_t dx = 0; dx < 12; dx++) {
      uint32_t px = mx + dx;
      if (px >= scr_w) break;
      if (dx == 0 || dy == 0 || dx == dy)
        bb[py * scr_w + px] = 0x00000000;
      else if (dx < dy)
        bb[py * scr_w + px] = 0xFFFFFFFF;
    }
  }

  sys_gfx_swap();
}

static void draw_win_char(int win_idx, uint32_t x, uint32_t y, char ch) {
  if (win_idx < 0 || win_idx >= MAX_WINDOWS || !windows[win_idx].active) return;
  window_t *w = &windows[win_idx];
  if (w->type == 1) return; // Terminal is read-only from IPC

  uint8_t idx = (uint8_t)ch;
  if (idx > 127) idx = 0;
  uint8_t *glyph = (uint8_t *)font8x8_basic[idx];
  for (uint32_t r = 0; r < 8; r++) {
    for (uint32_t c = 0; c < 8; c++) {
      if (glyph[r] & (1 << c)) {
        uint32_t px = x + c;
        uint32_t py = y + r;
        if (px < MAX_WIN_W && py < MAX_WIN_H) {
          w->canvas[py * MAX_WIN_W + px] = COL_TITLE_TXT;
        }
      }
    }
  }
}

void _start(void) {
  vbe_info_t vbe;
  sys_get_vbe_info(&vbe);

  bb = (uint32_t *)0x30000000;
  vga_buf = (uint16_t *)0x31000000;
  scr_w = vbe.width ? vbe.width : 1024;
  scr_h = vbe.height ? vbe.height : 768;

  for(int i=0; i<MAX_WINDOWS; i++) windows[i].active = 0;
  num_windows = 0;

  redraw();

  message_t msg;
  while (1) {
    if (sys_recv(&msg) != 0) continue;

    if (msg.type == IPC_MSG_MOUSE_EVENT) {
      uint32_t buttons = msg.data1 >> 24;
      uint32_t mx = msg.data1 & 0x00FFFFFF;
      uint32_t my = msg.data2;
      int left_now = (buttons & 1) ? 1 : 0;

      if (left_now && !mouse_left) {
        
        /* Start Menu Aciksa ve Tıklama Gelirse */
        if (start_menu_open) {
            uint32_t sm_y = scr_h - 36 - 120;
            if (mx <= 160 && my >= sm_y && my < sm_y + 120) {
              if (my < sm_y + 40) {
                  int tid = sys_exec("shell");
                  if (tid > 0) {
                     int w_idx = -1;
                     for (int k = 0; k < MAX_WINDOWS; k++) {
                        if (!windows[k].active) { w_idx = k; break; }
                     }
                     if (w_idx != -1) {
                        window_t *w = &windows[w_idx];
                        w->active = 1;
                        w->type = 1; // Terminal
                        w->task_id = (uint32_t)tid;
                        wm_memcpy((uint8_t*)w->title, (uint8_t*)"Terminal", 9);
                        w->w = 820; w->h = 560;
                        w->x = (scr_w - w->w) / 2;
                        w->y = 40;
                        z_order[num_windows] = w_idx;
                        num_windows++;
                     }
                  }
               }
              else if (my < sm_y + 70) {
                sys_exec("clock");
              }
            }
            start_menu_open = 0;
            redraw();
            mouse_x = mx; mouse_y = my; mouse_left = left_now;
            continue;
        }

        /* Taskbar Click */
        if (my >= scr_h - 36) {
          if (mx < 100) {
            start_menu_open = !start_menu_open;
            redraw();
            mouse_x = mx; mouse_y = my; mouse_left = left_now;
            continue;
          }

          int tb_x = 120;
          for (int i = 0; i < MAX_WINDOWS; i++) {
            if (windows[i].active) {
              if (mx >= tb_x && mx <= tb_x + 100) {
                set_focus(i);
                break;
              }
              tb_x += 110;
            }
          }
        } else {
          /* Window Click (Check from top to bottom Z-order) */
          for (int i = num_windows - 1; i >= 0; i--) {
            int w_idx = z_order[i];
            window_t *w = &windows[w_idx];
            if (mx >= w->x && mx < w->x + w->w && my >= w->y && my < w->y + w->h) {
              set_focus(w_idx);
              
              /* Close button click? */
              if (my >= w->y + 4 && my <= w->y + 26 && mx >= w->x + w->w - 26 && mx <= w->x + w->w - 4) {
                 sys_kill(w->task_id); // Görevi öldür
                 w->active = 0;
                 // Remove from z-order
                 for (int k = i; k < num_windows - 1; k++) z_order[k] = z_order[k+1];
                 num_windows--;
                 break;
              }
              /* Resize Handle drag? */
              else if (mx >= w->x + w->w - 15 && mx <= w->x + w->w && my >= w->y + w->h - 15 && my <= w->y + w->h) {
                resizing = 1;
                resize_win_id = w_idx;
                drag_ox = (int32_t)(mx - w->w); // Farenin width'e gore offset'i
                drag_oy = (int32_t)(my - w->h); // Farenin height'e gore offset'i
                break;
              }
              /* Title bar drag? */
              else if (my >= w->y && my < w->y + title_h + 2) {
                dragging = 1;
                drag_win_id = w_idx;
                drag_ox = (int32_t)(mx - w->x);
                drag_oy = (int32_t)(my - w->y);
                break;
              }
              break;
            }
          }
        }
      }

      if (!left_now && mouse_left) { dragging = 0; resizing = 0; }

      if (resizing && left_now && resize_win_id != -1) {
        window_t *w = &windows[resize_win_id];
        int32_t new_w = (int32_t)mx - drag_ox;
        int32_t new_h = (int32_t)my - drag_oy;
        
        /* Limitler */
        if (new_w < 100) new_w = 100;
        if (new_h < 60) new_h = 60;
        
        /* Buffer limitleri (sadece bitmap pencereler icin) */
        if (w->type == 0) {
           if (new_w > MAX_WIN_W) new_w = MAX_WIN_W;
           if (new_h > MAX_WIN_H) new_h = MAX_WIN_H;
        } else {
           if (new_w > (int32_t)scr_w) new_w = (int32_t)scr_w;
           if (new_h > (int32_t)scr_h - 36) new_h = (int32_t)scr_h - 36;
        }
        
        w->w = (uint32_t)new_w;
        w->h = (uint32_t)new_h;
      }
      else if (dragging && left_now && drag_win_id != -1) {
        window_t *w = &windows[drag_win_id];
        int32_t new_x = (int32_t)mx - drag_ox;
        int32_t new_y = (int32_t)my - drag_oy;
        if (new_x < 0) new_x = 0;
        if (new_y < 0) new_y = 0;
        if (new_x + (int32_t)w->w > (int32_t)scr_w) new_x = (int32_t)scr_w - (int32_t)w->w;
        if (new_y + (int32_t)w->h > (int32_t)scr_h - 36) new_y = (int32_t)scr_h - 36 - (int32_t)w->h;
        w->x = (uint32_t)new_x;
        w->y = (uint32_t)new_y;
      }

      mouse_x = mx; mouse_y = my; mouse_left = left_now;
      redraw();
    }
    
    if (msg.type == MSG_KEYPRESS) {
      if (num_windows > 0) {
        int active_win = z_order[num_windows - 1];
        (void)sys_send(windows[active_win].task_id, &msg);
        if (windows[active_win].type == 1) {
           redraw();
        }
      }
    }

    if (msg.type == IPC_MSG_WM_CREATE_WINDOW) {
      int free_idx = -1;
      for (int i=0; i<MAX_WINDOWS; i++) {
        if (!windows[i].active) { free_idx = i; break; }
      }
      if (free_idx != -1) {
        window_t *w = &windows[free_idx];
        w->active = 1;
        w->type = 0;
        w->task_id = msg.sender_id;
        w->w = msg.data1 & 0xFFFF;
        w->h = (msg.data1 >> 16) & 0xFFFF;
        w->bg_color = msg.data2;
        w->x = 100 + (free_idx * 30);
        w->y = 100 + (free_idx * 30);
        wm_memcpy((uint8_t*)w->title, (uint8_t*)"App", 4);
        
        // Fill bg
        for(uint32_t i=0; i<MAX_WIN_W * MAX_WIN_H; i++) w->canvas[i] = w->bg_color;

        z_order[num_windows++] = free_idx;
        
        message_t reply;
        reply.type = IPC_MSG_WM_CREATE_WINDOW;
        reply.data1 = free_idx;
        sys_send(msg.sender_id, &reply);
        redraw();
      }
    }

    if (msg.type == IPC_MSG_WM_DRAW_TEXT) {
      int win_id = msg.data1 & 0xFF;
      uint32_t x = (msg.data1 >> 8) & 0xFFF;
      uint32_t y = (msg.data1 >> 20) & 0xFFF;
      char chars[4];
      chars[0] = msg.data2 & 0xFF;
      chars[1] = (msg.data2 >> 8) & 0xFF;
      chars[2] = (msg.data2 >> 16) & 0xFF;
      chars[3] = (msg.data2 >> 24) & 0xFF;
      for(int i=0; i<4; i++) {
         if(chars[i]) {
            draw_win_char(win_id, x, y, chars[i]);
            x += 8;
         }
      }
    }

    if (msg.type == IPC_MSG_WM_FLUSH) {
      redraw();
    }
  }
}
