/*
 * Gummy OS - Kernel Main
 *
 * Başlatma: GDT(+TSS) → IDT → PMM → Paging → PIC → Timer → Tasks
 *           → ELF modül yükleme → Ring 3'e geçiş
 */

#include "elf.h"
#include "gdt_idt.h"
#include "ipc.h"
#include "multiboot.h"
#include "paging.h"
#include "pmm.h"
#include "task.h"
#include "timer.h"
#include "pci.h"
#include "vfs.h"

/* Gecici strcmp (libc olmadigi icin) */
static int kstrcmp(const char *s1, const char *s2) {
  while (*s1 && (*s1 == *s2)) {
    s1++; s2++;
  }
  return *(const unsigned char*)s1 - *(const unsigned char*)s2;
}

static multiboot_module_t *g_mods = 0;
static uint32_t g_mods_count = 0;

int kernel_exec_module(const char *name);
#include "e1000.h"
#include "ahci.h"
#include "vga.h"
#include "gfx.h"

extern uint32_t end;
multiboot_info_t *g_multiboot_info = (multiboot_info_t *)0;

/* VBE framebuffer bilgisi (varsayilan 0, VBE yoksa map edilmez) */
uint32_t g_fb_addr = 0u;
uint32_t g_fb_pitch = 0u;
uint32_t g_fb_width = 0u;
uint32_t g_fb_height = 0u;
uint8_t g_fb_bpp = 0u;
uint8_t g_fb_type = 0u;

typedef struct {
  uint16_t attributes;
  uint8_t window_a;
  uint8_t window_b;
  uint16_t granularity;
  uint16_t window_size;
  uint16_t segment_a;
  uint16_t segment_b;
  uint32_t win_func_ptr;
  uint16_t pitch;
  uint16_t width;
  uint16_t height;
  uint8_t w_char;
  uint8_t y_char;
  uint8_t planes;
  uint8_t bpp;
  uint8_t banks;
  uint8_t memory_model;
  uint8_t bank_size;
  uint8_t image_pages;
  uint8_t reserved0;
  uint8_t red_mask_size;
  uint8_t red_field_position;
  uint8_t green_mask_size;
  uint8_t green_field_position;
  uint8_t blue_mask_size;
  uint8_t blue_field_position;
  uint8_t reserved_mask_size;
  uint8_t reserved_field_position;
  uint8_t direct_color_attributes;
  uint32_t phys_base;
  uint32_t reserved1;
  uint16_t reserved2;
} __attribute__((packed)) vbe_mode_info_t;

static void vbe_extract_lfb(multiboot_info_t *mbi) {
  if (!mbi)
    return;

  if (!(mbi->flags & MULTIBOOT_FLAG_VBE) || mbi->vbe_mode_info == 0u)
    return;

  vbe_mode_info_t *mode = (vbe_mode_info_t *)(uintptr_t)mbi->vbe_mode_info;

  if (mode->phys_base == 0u || mode->pitch == 0u || mode->width == 0u ||
      mode->height == 0u)
    return;

  g_fb_addr = mode->phys_base;
  g_fb_pitch = (uint32_t)mode->pitch;
  g_fb_width = (uint32_t)mode->width;
  g_fb_height = (uint32_t)mode->height;
  g_fb_bpp = mode->bpp;
  g_fb_type = mode->memory_model;
}

static void map_user_readonly_range(uint32_t *page_dir, uint32_t start,
                                    uint32_t size) {
  uint32_t page_start;
  uint32_t page_end;

  if (!page_dir || size == 0u)
    return;

  page_start = start & ~4095u;
  page_end = (start + size + 4095u) & ~4095u;

  for (uint32_t addr = page_start; addr < page_end; addr += 4096u) {
    paging_map_to(page_dir, addr, addr, PAGE_USER);
  }
}

/* ============================================================ */
/*                 KERNEL IPC PING-PONG                         */
/* ============================================================ */

void kernel_ipc_poll(void) {
  message_t incoming;
  message_t response;
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);

  if (task_mailbox_receive(IPC_TASK_KERNEL, &incoming) != 0)
    return;

  if (incoming.type != IPC_MSG_PING)
    return;

  vga_print("Kernel: PING alindi\n", col_cyan);

  response.sender_id = IPC_TASK_KERNEL;
  response.type = IPC_MSG_PONG;
  response.data1 = incoming.data1;
  response.data2 = incoming.data2;

  (void)task_mailbox_send(incoming.sender_id, &response);
}

/* ============================================================ */
/*         KERNEL SAFE-POINT (Çöküşten Sonra Dönüş Noktası)    */
/* ============================================================ */

/*
 * kernel_idle_loop - fault_handler veya sys_exit, Ring 3 çöküşünden/
 * çıkışından sonra CPU'yu bu fonksiyona yönlendirir.
 *
 * Bu fonksiyon:
 *   - Veri segment yazmaçlarını (DS, ES, FS, GS) kernel segmentine ayarlar
 *   - Kesmeleri açık tutar (timer tikleri devam etsin)
 *   - hlt ile CPU'yu düşük güçte beklemeye alır
 *
 * Timer kesmeleri hâlâ çalışır → ekranda [TICK] mesajları görünür.
 * Bu, "modül çöktü/çıktı ama sistem ayakta" kanıtıdır.
 */
void kernel_idle_loop(void) {
  /* Segment yazmaçlarını kernel veri segmentine döndür */
  __asm__ volatile("mov $0x10, %%ax\n"
                   "mov %%ax, %%ds\n"
                   "mov %%ax, %%es\n"
                   "mov %%ax, %%fs\n"
                   "mov %%ax, %%gs\n"
                   :
                   :
                   : "ax");

  /* Kesmeleri aç (çöküş sırasında kapatılmış olabilir) */
  __asm__ volatile("sti");

  /* Sonsuz bekleme döngüsü — timer her 10ms'de uyandıracak */
  while (1) {
    __asm__ volatile("hlt");
  }
}

int kernel_exec_module(const char *name) {
  if (!g_mods || g_mods_count == 0) return -1;

  int mod_idx = -1;
  if (kstrcmp(name, "shell") == 0) mod_idx = 3;
  else if (kstrcmp(name, "clock") == 0) mod_idx = 4;
  
  if (mod_idx == -1 || (uint32_t)mod_idx >= g_mods_count) return -2;

  uint32_t mod_start = g_mods[mod_idx].mod_start;
  uint32_t mod_end = g_mods[mod_idx].mod_end;
  uint32_t mod_size = mod_end - mod_start;
  uint32_t entry_point = 0;
  uint32_t *module_pd = (uint32_t *)0;

  int elf_result = elf_load(mod_start, mod_size, &entry_point, &module_pd);
  if (elf_result != 0) return -3;

  uint32_t user_stack_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  if (!user_stack_phys) return -4;

  uint32_t user_stack_top = user_stack_phys + 4096;
  paging_map_to(module_pd, user_stack_phys, user_stack_phys, PAGE_USER_RW);

  if (g_fb_addr != 0u && g_fb_pitch != 0u && g_fb_height != 0u) {
    uint32_t lfb_size = g_fb_pitch * g_fb_height;
    paging_map_lfb_to(module_pd, g_fb_addr, lfb_size);
  }

  uint32_t bb_phys = (uint32_t)g_back_buffer;
  uint32_t bb_size = MAX_WIDTH * MAX_HEIGHT * 4;
  for (uint32_t offset = 0; offset < bb_size; offset += 4096) {
      paging_map_to(module_pd, 0x30000000 + offset, bb_phys + offset, PAGE_USER_RW);
  }

  uint32_t vga_phys = (uint32_t)g_vga_text_buffer;
  paging_map_to(module_pd, 0x31000000, vga_phys, PAGE_USER);

  static uint32_t dyn_task_id = 100;
  if (task_create_user(dyn_task_id, name, entry_point, user_stack_top, module_pd) < 0) {
    return -5;
  }
  
  dyn_task_id++;
  return (int)(dyn_task_id - 1);
}

/* ============================================================ */
/*                       KERNEL MAIN                            */
/* ============================================================ */

void kernel_main(uint32_t magic, uint32_t multiboot_info_addr) {
  multiboot_info_t *mbi = (multiboot_info_t *)multiboot_info_addr;
  g_multiboot_info = mbi;

  /* Multiboot VBE bilgilerini en basta cikar ki VGA surucusu grafik modunda miyiz anlasin */
  if (magic == MULTIBOOT_BOOTLOADER_MAGIC) {
    vbe_extract_lfb(mbi);
    gfx_init();
  }

  vga_init();

  uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t col_white = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
  uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
  uint8_t col_gray = VGA_MAKE_COLOR(VGA_LIGHT_GRAY, VGA_BLACK);

  vga_print("Gummy OS Baslatiliyor...\n", col_green);
  vga_print("========================================\n", col_gray);

  /* --- GDT + TSS + IDT ------------------------------------- */
  vga_print("[GDT] 6 girdi + TSS...", col_cyan);
  init_gdt();
  vga_print(" OK\n", col_green);

  vga_print("[IDT] Yukleniyor...", col_cyan);
  init_idt();
  vga_print(" OK\n", col_green);

  /* --- Multiboot ------------------------------------------- */
  vga_print("[MULTIBOOT] ", col_cyan);
  vga_print_hex(magic, col_white);
  if (magic != MULTIBOOT_BOOTLOADER_MAGIC) {
    vga_print(" GECERSIZ!\n", col_red);
    while (1) {
      __asm__ volatile("hlt");
    }
  }
  vga_print(" OK\n", col_green);

  if (g_fb_addr == 0u) {
    vga_print("[VBE] UYARI: Grafik modu baslatilamadi! ", col_red);
    vga_print("Bootloader (GRUB) yapilandirmasini kontrol edin.\n", col_yellow);
  } else {
    vga_print("[VBE] LFB=", col_cyan);
    vga_print_hex(g_fb_addr, col_white);
    vga_print(" ", col_cyan);
    vga_print_num(g_fb_width, col_white);
    vga_print("x", col_cyan);
    vga_print_num(g_fb_height, col_white);
    vga_print("x", col_cyan);
    vga_print_num((uint32_t)g_fb_bpp, col_white);
    vga_print(" OK\n", col_green);
  }

  if (mbi->flags & MULTIBOOT_FLAG_MEM) {
    vga_print("[RAM] ~", col_cyan);
    vga_print_num((mbi->mem_lower + mbi->mem_upper) / 1024, col_green);
    vga_print(" MB\n", col_green);
  }

  /* --- PMM ------------------------------------------------- */
  vga_print("[PMM] ", col_cyan);
  uint32_t pmm_start = (uint32_t)&end;
  
  /* Multiboot modülleri PMM'den önce gelmeli, kernel_end ile modül sınırını birleştir */
  if ((mbi->flags & MULTIBOOT_FLAG_MODS) && mbi->mods_count > 0) {
    multiboot_module_t *mods = (multiboot_module_t *)mbi->mods_addr;
    for (uint32_t i = 0; i < mbi->mods_count; i++) {
        if (mods[i].mod_end > pmm_start) {
            pmm_start = mods[i].mod_end;
        }
    }
  }

  /* PMM Bitmap başlangıcını 4KB hizala */
  pmm_start = (pmm_start + 4095) & ~4095;

  /* Yönetilecek bellek miktarını hesapla */
  uint32_t total_ram = 1024 * 1024 + (mbi->mem_upper * 1024);
  uint32_t managed_size = 0;
  if (total_ram > pmm_start) {
      managed_size = total_ram - pmm_start;
  }

  pmm_init(pmm_start, managed_size);

  /* Bitmap'ten sonraki alanı boş (usable) olarak işaretle */
  uint32_t total_pages_calc = managed_size / PMM_PAGE_SIZE;
  uint32_t bitmap_bytes = ((total_pages_calc + 31) / 32) * 4;
  uint32_t usable_start = (pmm_start + bitmap_bytes + 4095) & ~4095;
  uint32_t usable_size = total_ram > usable_start ? total_ram - usable_start : 0;
  
  pmm_mark_region(usable_start, usable_size, 0);
  pmm_stats_t stats;
  pmm_get_stats(&stats);
  vga_print_num(stats.free_pages * 4, col_green);
  vga_print(" KB serbest  OK\n", col_green);

  /* --- Paging ---------------------------------------------- */
  vga_print("[PAGING] 8MB identity map...", col_cyan);
  paging_init();
  vga_print(" OK\n", col_green);

  /* --- PIC + Timer + Task ---------------------------------- */
  vga_print("[PIC] Remap...", col_cyan);
  pic_remap();
  vga_print(" OK\n", col_green);

  vga_print("[PIT] 100Hz...", col_cyan);
  timer_init();
  irq_register(0, timer_callback);
  vga_print(" OK\n", col_green);

  vga_print("[TASK] Kernel gorevi...", col_cyan);
  task_init();
  vga_print(" OK\n", col_green);

  vga_print("[VFS] Root hazirlaniyor...", col_cyan);
  vfs_init();
  vga_print(" OK\n", col_green);

  /* --- PCI Bus Tarama --------------------------------------- */
  pci_init();
  e1000_init();
  ahci_init();

  /* ============================================================ */
  /*    FAZ 12: ELF MODÜL YÜKLEME                                */
  /* ============================================================ */
  vga_print("\n", col_gray);
  vga_print("========================================\n", col_yellow);
  vga_print("  ELF MODUL YUKLEME\n", col_yellow);
  vga_print("========================================\n", col_yellow);

  /* Multiboot modülü var mı kontrol et */
  if (!(mbi->flags & MULTIBOOT_FLAG_MODS) || mbi->mods_count == 0) {
    vga_print("[HATA] Initrd modulu bulunamadi!\n", col_red);
    vga_print("Bootloader (GRUB) gerekli modulleri yukleyemedi.\n",
              col_white);
    while (1) {
      __asm__ volatile("hlt");
    }
  }

  multiboot_module_t *mods = (multiboot_module_t *)mbi->mods_addr;
  g_mods = mods;
  g_mods_count = mbi->mods_count;

  uint32_t first_entry_point = 0;
  uint32_t first_user_stack_top = 0;
  uint32_t user_module_count = (mbi->mods_count < 5u) ? mbi->mods_count : 5u;

  vga_print("[MODUL] Toplam initrd girdisi: ", col_cyan);
  vga_print_num(mbi->mods_count, col_white);
  vga_print("\n", col_cyan);

  /* ============================================================ */
  /*    RING 3 GOREVLERI OLUSTUR                                */
  /* ============================================================ */

  /* TSS kernel stack */
  extern uint8_t stack_top;
  tss_set_kernel_stack((uint32_t)&stack_top);

  for (uint32_t i = 0; i < mbi->mods_count; i++) {
    uint32_t mod_start = mods[i].mod_start;
    uint32_t mod_end = mods[i].mod_end;
    uint32_t mod_size = mod_end - mod_start;
    uint32_t entry_point = 0;
    uint32_t *module_pd = (uint32_t *)0;
    uint32_t user_stack_phys;
    uint32_t user_stack_top;
    int elf_result;

    vga_print("[MODUL] #", col_cyan);
    vga_print_num(i + 1, col_white);
    vga_print(" Adres: ", col_cyan);
    vga_print_hex(mod_start, col_white);
    vga_print(" - ", col_cyan);
    vga_print_hex(mod_end, col_white);
    vga_print(" (", col_cyan);
    vga_print_num(mod_size, col_white);
    vga_print(" byte)\n", col_cyan);

    if (i >= user_module_count) {
      vga_print("[MODUL] Veri modulu olarak ayrildi. ELF yukleme atlandi.\n",
                col_cyan);
      continue;
    }

    elf_result = elf_load(mod_start, mod_size, &entry_point, &module_pd);
    if (elf_result != 0) {
      vga_print("[HATA] ELF yukleme basarisiz! Kod: ", col_red);
      vga_print_num((uint32_t)(-elf_result), col_white);
      vga_print("\n", col_red);
      while (1) {
        __asm__ volatile("hlt");
      }
    }

    user_stack_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    if (!user_stack_phys) {
      vga_print("[HATA] User stack tahsis edilemedi!\n", col_red);
      while (1) {
        __asm__ volatile("hlt");
      }
    }

    user_stack_top = user_stack_phys + 4096;
    paging_map_to(module_pd,
                  user_stack_phys,
                  user_stack_phys,
                  PAGE_USER_RW);

    /* Framebuffer (LFB) alanini kullanici modulunun PD'sine map et */
    if (g_fb_addr != 0u && g_fb_pitch != 0u && g_fb_height != 0u) {
      uint32_t lfb_size = g_fb_pitch * g_fb_height;
      paging_map_lfb_to(module_pd, g_fb_addr, lfb_size);
    }

    /* Back Buffer alanini kullanici modülüne map et (0x30000000 adresine) */
    uint32_t bb_phys = (uint32_t)g_back_buffer;
    uint32_t bb_size = MAX_WIDTH * MAX_HEIGHT * 4;
    for (uint32_t offset = 0; offset < bb_size; offset += 4096) {
        paging_map_to(module_pd, 0x30000000 + offset, bb_phys + offset, PAGE_USER_RW);
    }

    /* VGA metin tamponunu kullanici modulune map et (0x31000000 adresine, read-only) */
    uint32_t vga_phys = (uint32_t)g_vga_text_buffer;
    paging_map_to(module_pd, 0x31000000, vga_phys, PAGE_USER);

    /* Sadece KBD, MOUSE ve WM boot sirasinda otomatik baslasin! (Shell ve Clock dinamik acilacak) */
    if (i == 3u || i == 4u) continue;

    /* Modul isimleri: 0=kbd, 1=mouse, 2=wm */
    const char *mod_name = (i == 0u) ? "kbd" : (i == 1u) ? "mouse" : (i == 2u) ? "wm" : "module";
    if (task_create_user(i + 1, mod_name, entry_point, user_stack_top,
                         module_pd) < 0) {
      vga_print("[HATA] Task kaydi olusturulamadi!\n", col_red);
      while (1) {
        __asm__ volatile("hlt");
      }
    }

    if (i == 4u && mbi->mods_count > 5u) {
      map_user_readonly_range(module_pd,
                              mods[5].mod_start,
                              mods[5].mod_end - mods[5].mod_start);
    }

    if (i == 0) {
      first_entry_point = entry_point;
      first_user_stack_top = user_stack_top;
    }
  }

  if (mbi->mods_count == 0) {
    vga_print("[HATA] Baslatilacak modul yok!\n", col_red);
    while (1) {
      __asm__ volatile("hlt");
    }
  }

  /* Kesmeler açık */
  __asm__ volatile("sti");

  vga_print("\n[RING 3] Ilk kullanici modulune gecis yapiliyor...\n", col_yellow);
  vga_print("[RING 3] Entry: ", col_cyan);
  vga_print_hex(first_entry_point, col_white);
  vga_print("\n", col_cyan);

  /* Ring 3'e atla — ilk ELF modülünün (keyboard) _start fonksiyonu çalışacak */
  paging_load_cr3((uint32_t)task_get_by_id(IPC_TASK_KEYBOARD)->page_dir);
  task_set_current(task_get_by_id(IPC_TASK_KEYBOARD));
  switch_to_user_mode(first_entry_point, first_user_stack_top);

  /* Buraya ulaşılmamalı */
  vga_print("[HATA] Ring 3 gecisi basarisiz!\n", col_red);
  while (1) {
    __asm__ volatile("hlt");
  }
}
