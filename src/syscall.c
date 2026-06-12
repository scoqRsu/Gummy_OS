/*
 * Gummy OS - Sistem Çağrısı (Syscall) Uygulaması
 *
 * int 0x80 ile Ring 3'ten gelen istekleri işler.
 *
 * Syscall Tablosu:
 *   EAX = 1 : sys_print(EBX=string, ECX=renk)
 *   EAX = 2 : sys_exit() — Görevi sonlandır, kernel_idle_loop'a dön
 *   EAX = 3 : sys_send(EBX=hedef task ID, ECX=message_t*)
 *   EAX = 4 : sys_recv(EBX=message_t*)
 *   EAX = 5 : sys_inb(EBX=port)
 *   EAX = 6 : sys_outb(EBX=port, ECX=value)
 *   EAX = 7 : sys_irq_subscribe(EBX=irq)
 *   EAX = 10: sys_clear_screen()
 *   EAX = 11: sys_kill_task(EBX=hedef task ID)
 *
 * Güvenlik: String adresi (EBX) doğrulaması ileride eklenebilir.
 * Şu an basit bir dispatcher olarak çalışır.
 */

#include "gfx.h"

extern int kernel_exec_module(const char *name);
#include "syscall.h"
#include "elf.h"
#include "pci.h"
#include "e1000.h"
#include "gummy_api.h"
#include "ipc.h"
#include "multiboot.h"
#include "paging.h"
#include "pmm.h"
#include "task.h"
#include "timer.h"
#include "vga.h"
#include "vfs.h"

/* ============================================================ */
/*              KERNEL BAĞIMLILIKLARI (extern)                  */
/* ============================================================ */

/* fault_handler'da da kullanılan kernel safe-point */
extern void kernel_idle_loop(void);
extern uint8_t stack_top; /* boot.s: kernel yığın tepesi */
extern multiboot_info_t *g_multiboot_info;
extern uint32_t g_fb_addr;
extern uint32_t g_fb_pitch;
extern uint32_t g_fb_width;
extern uint32_t g_fb_height;
extern uint32_t g_mouse_x;
extern uint32_t g_mouse_y;
extern uint8_t g_fb_bpp;
extern uint8_t g_fb_type;
extern void pic_unmask_irq(uint8_t irq_num);

/* IRQ abone tablosu: her IRQ icin tek abone (mikrocekirdek surucu modeli). */
static uint32_t irq_subscribers[16];
static uint8_t irq_subscribers_ready = 0;

static void irq_subscribers_init_once(void) {
  if (irq_subscribers_ready)
    return;

  for (int i = 0; i < 16; i++) {
    irq_subscribers[i] = IRQ_SUBSCRIBER_NONE;
  }
  irq_subscribers_ready = 1;
}

uint32_t syscall_irq_get_subscriber(uint8_t irq_num) {
  irq_subscribers_init_once();
  if (irq_num >= 16)
    return IRQ_SUBSCRIBER_NONE;
  return irq_subscribers[irq_num];
}

static inline uint8_t k_inb(uint16_t port) {
  uint8_t value;
  __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
  return value;
}

static inline void k_outb(uint16_t port, uint8_t value) {
  __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint16_t k_inw(uint16_t port) {
  uint16_t value;
  __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
  return value;
}

static inline void k_outw(uint16_t port, uint16_t value) {
  __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

/* ============================================================ */
/*              SYS_PRINT — Ekrana yazı yaz (EAX=1)            */
/* ============================================================ */

/*
 * sys_print - Ring 3'ten gelen yazı yazma isteğini işler.
 *
 * Ring 3 kodu VGA belleğine (0xB8000) doğrudan erişemez çünkü
 * PAGE_USER izni kaldırılmıştır. Bunun yerine bu syscall ile
 * çekirdekten yazmasını ister.
 *
 * Parametreler (isr_regs_t üzerinden):
 *   regs->ebx : Null-terminated string'in adresi
 *   regs->ecx : VGA renk byte'ı (VGA_MAKE_COLOR ile oluşturulmuş)
 */
static void sys_print(isr_regs_t *regs) {
  const char *str = (const char *)regs->ebx;
  uint8_t color = (uint8_t)(regs->ecx & 0xFF);

  /*
   * TODO: Güvenlik — str adresinin gerçekten kullanıcı alanında
   * olup olmadığını kontrol et. Kötü niyetli bir modül çekirdek
   * belleğini okutabilir. Şimdilik basit tutuyoruz.
   */
  vga_print(str, color);
}

/* ============================================================ */
/*              SYS_EXIT — Görevi sonlandır (EAX=2)            */
/* ============================================================ */

/*
 * sys_exit - Ring 3 görevini düzgünce sonlandırır.
 *
 * fault_handler'daki Ring 3 kurtarma mekanizmasını kullanır:
 * iret frame'ini değiştirerek CPU'yu kernel_idle_loop'a yönlendirir.
 *
 * isr_common_stub'daki iret şu değerleri geri yükleyecek:
 *   EIP     = kernel_idle_loop
 *   CS      = 0x08 (Kernel Code)
 *   EFLAGS  = 0x202 (IF açık)
 *   SS:ESP  = Kernel stack (Ring geçişi için)
 */
static void sys_exit(isr_regs_t *regs) {
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  task_t *current = task_get_current();
  task_t *kernel_task = task_get_by_id(IPC_TASK_KERNEL);
  task_t *next;
  uint32_t current_id = 0u;

  vga_print("[KERNEL] Modul sys_exit ile sonlandirildi.\n", col_cyan);

  if (current && current->id != IPC_TASK_KERNEL) {
    current_id = current->id;
    (void)task_kill(current_id);

    if (kernel_task && kernel_task->page_dir) {
      paging_load_cr3((uint32_t)kernel_task->page_dir);
      task_set_current(kernel_task);
    }

    task_cleanup(current_id);
  }

  next = task_get_next_ready_user();
  if (next) {
    task_switch_context(next, regs);
    return;
  }

  /* iret frame'ini kernel_idle_loop'a yönlendir */
  task_set_current(task_get_by_id(IPC_TASK_KERNEL));
  regs->eip = (uint32_t)kernel_idle_loop;
  regs->cs = 0x08;      /* Kernel Code Segment */
  regs->eflags = 0x202; /* IF açık, Reserved bit 1 set */

  /*
   * Ring 3 → Ring 0 geçişi: iret, SS:ESP'yi de pop edecek.
   * Kernel yığınını kullanması için bu değerleri ayarlıyoruz.
   */
  regs->user_esp = (uint32_t)&stack_top;
  regs->user_ss = 0x10; /* Kernel Data Segment */
}

static void sys_clear_screen(isr_regs_t *regs) {
  vga_clear(VGA_MAKE_COLOR(VGA_LIGHT_GRAY, VGA_BLACK));
  regs->eax = 0;
}

static void sys_kill_task(isr_regs_t *regs) {
  task_t *current = task_get_current();
  uint32_t target_id = regs->ebx;

  if (target_id == IPC_TASK_KERNEL || !current || target_id == current->id) {
    regs->eax = 0;
    return;
  }

  if (task_kill(target_id) != 0) {
    regs->eax = 0;
    return;
  }

  task_cleanup(target_id);
  regs->eax = 1u;
}

static void sys_get_initrd_addr(isr_regs_t *regs) {
  uint32_t requested_index = regs->ebx;
  uint32_t module_index;
  multiboot_module_t *mods;

  if (!g_multiboot_info || !(g_multiboot_info->flags & MULTIBOOT_FLAG_MODS)) {
    regs->eax = 0;
    return;
  }

  if (requested_index == 0u) {
    if (g_multiboot_info->mods_count == 0u) {
      regs->eax = 0;
      return;
    }
    module_index = g_multiboot_info->mods_count - 1u; /* son initrd */
  } else {
    module_index = requested_index;
  }

  if (module_index >= g_multiboot_info->mods_count) {
    regs->eax = 0;
    return;
  }

  mods = (multiboot_module_t *)g_multiboot_info->mods_addr;
  regs->eax = mods[module_index].mod_start;
}

static void sys_wait(isr_regs_t *regs) {
  task_t *self = task_get_current();
  task_t *target;
  uint32_t target_id = regs->ebx;

  if (!self || self->id == IPC_TASK_KERNEL || target_id == 0u ||
      target_id == self->id) {
    regs->eax = 1;
    return;
  }

  target = task_get_by_id(target_id);
  if (!target || target->state == TASK_DEAD || target->state == TASK_FREE) {
    regs->eax = 0;
    return;
  }

  regs->eax = 0;

  while (1) {
    target = task_get_by_id(target_id);
    if (!target || target->state == TASK_DEAD || target->state == TASK_FREE)
      return;
    task_sleep_on(&target->wait_queue, regs);
  }
}

/* ============================================================ */
/*    SYS_YIELD — Gönüllü CPU bırak (EAX=27)                    */
/* ============================================================ */

static void sys_yield(isr_regs_t *regs) {
  task_t *current = task_get_current();
  task_t *next;

  if (!current || current->id == IPC_TASK_KERNEL) {
    regs->eax = 0;
    return;
  }

  next = task_get_next_ready_user();
  if (next && next != current) {
    current->state = TASK_READY;
    current->ticks = 0;
    task_switch_context(next, regs);
    return;
  }

  regs->eax = 0;
}

static void sys_exec_handler(isr_regs_t *regs) {
  const char *mod_name = (const char *)regs->ebx;
  regs->eax = (uint32_t)kernel_exec_module(mod_name);
}

/* ============================================================ */
/*              SYS_SEND — Mesaj gonder (EAX=3)               */
/* ============================================================ */

static uint32_t syscall_sender_id(const isr_regs_t *regs) {
  task_t *current = task_get_current();

  if ((regs->cs & 0x3) == 0x3) {
    if (current)
      return current->id;
    return IPC_TASK_KEYBOARD;
  }

  if (!current)
    return IPC_TASK_KERNEL;
  return current->id;
}

static void sys_send(isr_regs_t *regs) {
  uint32_t target_id = regs->ebx;
  message_t *src = (message_t *)regs->ecx;
  message_t msg;

  if (!src) {
    regs->eax = 1;
    return;
  }

  msg.sender_id = syscall_sender_id(regs);
  msg.type = src->type;
  msg.data1 = src->data1;
  msg.data2 = src->data2;

  task_t *target = task_get_by_id(target_id);
  int was_blocked = (target && target->state == TASK_BLOCKED) ? 1 : 0;

  if (task_mailbox_send(target_id, &msg) == 0) {
    regs->eax = 0;
    /* Hedef gorev BLOCKED ise uyandir ve hemen ona gec */
    if (was_blocked) {
      scheduler_preempt(target, regs);
    }
  } else {
    regs->eax = 1;
  }
}

/* ============================================================ */
/*              SYS_RECV — Mesaj al (EAX=4)                   */
/* ============================================================ */

static void sys_recv(isr_regs_t *regs) {
  uint32_t self_id = syscall_sender_id(regs);
  message_t *dst = (message_t *)regs->ebx;
  message_t msg;
  task_t *self = task_get_by_id(self_id);

  if (!dst) {
    regs->eax = 1;
    return;
  }

  if (!self) {
    regs->eax = 1;
    return;
  }

  while (task_mailbox_receive(self_id, &msg) != 0) {
    task_sleep_on(&self->ipc_wait_queue, regs);
  }

  dst->sender_id = msg.sender_id;
  dst->type = msg.type;
  dst->data1 = msg.data1;
  dst->data2 = msg.data2;
  regs->eax = 0;
}

/* ============================================================ */
/*             SYS_INB / SYS_OUTB / IRQ_SUBSCRIBE             */
/* ============================================================ */

static void sys_inb(isr_regs_t *regs) {
  uint16_t port = (uint16_t)(regs->ebx & 0xFFFF);
  regs->eax = (uint32_t)k_inb(port);
}

static void sys_outb(isr_regs_t *regs) {
  uint16_t port = (uint16_t)(regs->ebx & 0xFFFF);
  uint8_t value = (uint8_t)(regs->ecx & 0xFF);
  k_outb(port, value);
  regs->eax = 0;
}

static void sys_inw(isr_regs_t *regs) {
  uint16_t port = (uint16_t)(regs->ebx & 0xFFFF);
  regs->eax = (uint32_t)k_inw(port);
}

static void sys_outw(isr_regs_t *regs) {
  uint16_t port = (uint16_t)(regs->ebx & 0xFFFF);
  uint16_t value = (uint16_t)(regs->ecx & 0xFFFF);
  k_outw(port, value);
  regs->eax = 0;
}

static void sys_irq_subscribe(isr_regs_t *regs) {
  uint32_t irq_num = regs->ebx;
  uint32_t sender_id = syscall_sender_id(regs);

  irq_subscribers_init_once();

  if (irq_num >= 16) {
    regs->eax = 1;
    return;
  }

  irq_subscribers[irq_num] = sender_id;
  pic_unmask_irq((uint8_t)irq_num);
  regs->eax = 0;
}

/* ============================================================ */
/*    SYS_GET_MEM_INFO — Bellek istatistikleri (EAX=8)          */
/* ============================================================ */

/*
 * sys_get_mem_info - PMM'den toplam ve kullanilan sayfa sayisini okur,
 * EBX'in gosterdigi mem_info_t yapisina yazar.
 */
static void sys_get_mem_info(isr_regs_t *regs) {
  mem_info_t *info = (mem_info_t *)regs->ebx;
  pmm_stats_t stats;

  if (!info) {
    regs->eax = 1;
    return;
  }

  pmm_get_stats(&stats);
  info->total_pages = stats.total_pages;
  info->used_pages  = stats.used_pages;
  regs->eax = 0;
}

/* ============================================================ */
/*    SYS_GET_TASK_INFO — Gorev bilgisi (EAX=9)                 */
/* ============================================================ */

/*
 * sys_get_task_info - Verilen indeksteki goreve ait id, state ve name
 * alanlarini ECX'in gosterdigi task_info_t yapisina kopyalar.
 * Indeks sinir disi ise EAX=0, aksi halde EAX=1 doner.
 */
static void k_strncpy_sc(char *dst, const char *src, uint32_t n) {
  uint32_t i;
  for (i = 0; i < n - 1u && src[i] != '\0'; i++)
    dst[i] = src[i];
  dst[i] = '\0';
}

static void sys_get_task_info(isr_regs_t *regs) {
  uint32_t index = regs->ebx;
  task_info_t *info = (task_info_t *)regs->ecx;
  task_t *task;

  if (!info) {
    regs->eax = 0;
    return;
  }

  task = task_get_by_index(index);
  if (!task) {
    regs->eax = 0;
    return;
  }

  info->id    = task->id;
  info->state = (task->state == TASK_FREE) ? (uint32_t)TASK_DEAD
                                           : (uint32_t)task->state;
  k_strncpy_sc(info->name, task->name, 16u);
  regs->eax = 1;
}

static void sys_get_vbe_info(isr_regs_t *regs) {
  vbe_info_t *info = (vbe_info_t *)regs->ebx;

  if (!info) {
    regs->eax = 1u;
    return;
  }

  info->phys_base = g_fb_addr;
  info->pitch = g_fb_pitch;
  info->width = g_fb_width;
  info->height = g_fb_height;
  info->bpp = g_fb_bpp;
  info->type = g_fb_type;
  info->reserved[0] = 0u;
  info->reserved[1] = 0u;
  regs->eax = 0u;
}

/* ============================================================ */
/*    SYS_NET_INFO — Ag karti bilgisi (EAX=18)                 */
/* ============================================================ */

static void sys_net_info(isr_regs_t *regs) {
  net_info_t *info = (net_info_t *)regs->ebx;
  pci_device_t e1000;

  if (!info) {
    regs->eax = 1u;
    return;
  }

  e1000 = pci_get_e1000_info();
  info->found        = (uint32_t)e1000.found;
  info->vendor_id    = (uint32_t)e1000.vendor_id;
  info->device_id    = (uint32_t)e1000.device_id;
  info->bar0         = e1000.bar0;
  info->irq_line     = (uint32_t)e1000.irq_line;
  info->bus          = (uint32_t)e1000.bus;
  info->slot         = (uint32_t)e1000.slot;
  info->func         = (uint32_t)e1000.func;
  info->bar0_is_mmio = (uint32_t)e1000.bar0_is_mmio;
  regs->eax = 0u;
}

/* ============================================================ */
/*    SYS_NIC_STATUS — E1000 Ag Karti Durumu (EAX=19)          */
/* ============================================================ */

static void sys_nic_status(isr_regs_t *regs) {
  nic_status_t *status = (nic_status_t *)(uintptr_t)regs->ebx;

  if (!status) {
    regs->eax = 1u;
    return;
  }

  e1000_nic_status_t e1000_status = e1000_get_nic_status();

  for (int i = 0; i < 6; i++) {
    status->mac[i] = e1000_status.mac[i];
    status->last_src_mac[i] = e1000_status.last_src_mac[i];
  }
  status->link_up       = e1000_status.link_up;
  status->initialized   = e1000_status.initialized;
  status->speed         = e1000_status.speed;
  status->rx_count      = e1000_status.rx_count;
  status->bar0          = e1000_status.bar0;
  status->irq           = e1000_status.irq;
  status->last_eth_type = e1000_status.last_eth_type;

  regs->eax = 0u;
}

/* ============================================================ */
/*    SYS_NET_SEND — Ham paket gonderimi (EAX=20)              */
/* ============================================================ */

static void sys_net_send(isr_regs_t *regs) {
  void *data = (void *)(uintptr_t)regs->ebx;
  uint32_t length = regs->ecx;

  if (!data || length == 0) {
    regs->eax = 1u;
    return;
  }

  e1000_send_packet(data, (uint16_t)length);
  regs->eax = 0u;
}

/* ============================================================ */
/*    SYS_SET_MOUSE_POS — Fare koordinatlarini guncelle (EAX=24)  */
/* ============================================================ */

static void sys_set_mouse_pos(isr_regs_t *regs) {
  uint32_t x = regs->ebx;
  uint32_t y = regs->ecx;

  /* Ekran sinirlari icinde tut */
  if (x >= g_fb_width) x = g_fb_width - 1;
  if (y >= g_fb_height) y = g_fb_height - 1;

  g_mouse_x = x;
  g_mouse_y = y;

  /* Imleci aninda guncellemek icin buffer swap tetikle */
  gfx_swap_buffers();
  
  regs->eax = 0;
}

/* ============================================================ */
/*    SYS_GFX_SWAP — Ekran tamponunu tazele (EAX=25)            */
/* ============================================================ */

static void sys_gfx_swap(isr_regs_t *regs) {
  g_wm_active = 1;
  gfx_swap_buffers();
  regs->eax = 0;
}

/* ============================================================ */
/*    SYS_KILL — Görevi sonlandır (EAX=26)                      */
/* ============================================================ */

static void sys_kill_handler(isr_regs_t *regs) {
  uint32_t target_id = regs->ebx;
  regs->eax = (uint32_t)task_kill(target_id);
}

/* (Saha onceden kaldirildi) */

/* ============================================================ */
/*              SYS_OPEN, SYS_READ, SYS_CLOSE                  */
/* ============================================================ */

static void sys_open(isr_regs_t *regs) {
  char *filename = (char *)regs->ebx;
  task_t *current = task_get_current();
  
  if (!current || !filename || !fs_root) {
    regs->eax = (uint32_t)-1;
    return;
  }

  vfs_node_t *node = vfs_finddir(fs_root, filename);
  if (!node) {
    uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
    vga_print("[VFS Debug] sys_open '", col_yellow);
    vga_print(filename, col_yellow);
    vga_print("' dizinini/dosyasini bulamadi.\n", col_yellow);
    regs->eax = (uint32_t)-1;
    return;
  }

  for (int i = 0; i < 16; i++) {
    if (current->fd_table[i] == 0) {
      current->fd_table[i] = node;
      regs->eax = (uint32_t)i;
      return;
    }
  }

  regs->eax = (uint32_t)-1;
}

static void sys_read(isr_regs_t *regs) {
  int fd = (int)regs->ebx;
  uint32_t offset = regs->ecx;
  uint32_t size = regs->edx;
  uint8_t *buffer = (uint8_t *)regs->esi;
  task_t *current = task_get_current();

  if (!current || fd < 0 || fd >= 16 || !current->fd_table[fd] || !buffer) {
    regs->eax = 0;
    return;
  }

  regs->eax = vfs_read(current->fd_table[fd], offset, size, buffer);
}

static void sys_close(isr_regs_t *regs) {
  int fd = (int)regs->ebx;
  task_t *current = task_get_current();

  if (!current || fd < 0 || fd >= 16) {
    regs->eax = (uint32_t)-1;
    return;
  }

  current->fd_table[fd] = 0;
  regs->eax = 0;
}

/*
 * sys_readdir - Dizin girdisini guvenli sekilde User Space'e kopyalar.
 *
 * Kernel'deki VFS readdir fonksiyonu kernel-space pointer dondurur.
 * Bu syscall, o pointer'in icerigini kullanicinin sagladigi buffer'a
 * byte-byte kopyalar. Boylece Ring 3 kernel bellegine erismez.
 *
 * Parametreler:
 *   EBX: fd (dosya tanimlayicisi — dizin icin acilmis olmali)
 *   ECX: index (kacinci girdi isteniyor, 0-indexed)
 *   EDX: struct dirent *user_buffer (kullanici alani tamponu)
 *
 * Donus:
 *   EAX = 1 : Basarili, user_buffer dolduruldu
 *   EAX = 0 : Dizin sonu veya hata
 */
static void sys_readdir(isr_regs_t *regs) {
  int fd = (int)regs->ebx;
  uint32_t index = regs->ecx;
  struct dirent *user_buf = (struct dirent *)regs->edx;
  task_t *current = task_get_current();

  if (!current || fd < 0 || fd >= 16 || !current->fd_table[fd] || !user_buf) {
    regs->eax = 0;
    return;
  }

  /* VFS'den kernel-space dirent pointer'i al */
  struct dirent *kd = vfs_readdir(current->fd_table[fd], index);
  if (!kd) {
    regs->eax = 0;
    return;
  }

  /* Kernel -> User Space guvenli kopyalama (byte-byte) */
  uint8_t *src = (uint8_t *)kd;
  uint8_t *dst = (uint8_t *)user_buf;
  uint32_t i;
  for (i = 0; i < sizeof(struct dirent); i++)
    dst[i] = src[i];

  regs->eax = 1;
}

/* ============================================================ */
/*              SYSCALL DISPATCHER (Ana İşleyici)              */
/* ============================================================ */

/*
 * syscall_handler - int 0x80 ana dağıtıcısı.
 *
 * syscall_common_stub (interrupts.s) tarafından çağrılır.
 * EAX yazmacındaki numaraya göre uygun sys_* fonksiyonunu çağırır.
 *
 * Bilinmeyen syscall numarası için hata mesajı yazdırır.
 */
void syscall_handler(isr_regs_t *regs) {
  uint32_t syscall_num = regs->eax;

  switch (syscall_num) {
  case SYS_PRINT:
    sys_print(regs);
    break;

  case SYS_EXIT:
    sys_exit(regs);
    break;

  case SYS_SEND:
    sys_send(regs);
    break;

  case SYS_RECV:
    sys_recv(regs);
    break;

  case SYS_INB:
    sys_inb(regs);
    break;

  case SYS_OUTB:
    sys_outb(regs);
    break;

  case SYS_IRQ_SUBSCRIBE:
    sys_irq_subscribe(regs);
    break;

  case SYS_GET_MEM_INFO:
    sys_get_mem_info(regs);
    break;

  case SYS_GET_TASK_INFO:
    sys_get_task_info(regs);
    break;

  case SYS_CLEAR_SCREEN:
    sys_clear_screen(regs);
    break;

  case SYS_KILL_TASK:
    sys_kill_task(regs);
    break;

  case SYS_GET_INITRD_ADDR:
    sys_get_initrd_addr(regs);
    break;

  case SYS_EXEC:
    sys_exec_handler(regs);
    break;

  case SYS_WAIT:
    sys_wait(regs);
    break;

  case SYS_INW:
    sys_inw(regs);
    break;

  case SYS_OUTW:
    sys_outw(regs);
    break;

  case SYS_GET_VBE_INFO:
    sys_get_vbe_info(regs);
    break;

  case SYS_NET_INFO:
    sys_net_info(regs);
    break;

  case SYS_NIC_STATUS:
    sys_nic_status(regs);
    break;

  case SYS_NET_SEND:
    sys_net_send(regs);
    break;

  case SYS_NET_RECV: {
    /* EBX: kullanici buffer adresi, ECX: max uzunluk */
    void *user_buf = (void *)regs->ebx;
    uint16_t max_len = (uint16_t)(regs->ecx & 0xFFFFu);
    regs->eax = (uint32_t)e1000_recv_packet(user_buf, max_len);
    break;
  }

  case SYS_ARP_QUERY: {
    /* EBX: IP adresi (little-endian u32), ECX: mac_out[6] adresi */
    uint32_t ip_addr = regs->ebx;
    uint8_t *mac_out = (uint8_t *)regs->ecx;
    regs->eax = (uint32_t)e1000_arp_lookup(ip_addr, mac_out);
    break;
  }

  case SYS_GET_TICKS:
    regs->eax = timer_get_ticks();
    break;

  case SYS_SET_MOUSE_POS:
    sys_set_mouse_pos(regs);
    break;

  case SYS_GFX_SWAP:
    sys_gfx_swap(regs);
    break;

  case SYS_KILL:
    sys_kill_handler(regs);
    break;

  case SYS_YIELD:
    sys_yield(regs);
    break;

  case SYS_OPEN:
    sys_open(regs);
    break;

  case SYS_READ:
    sys_read(regs);
    break;

  case SYS_CLOSE:
    sys_close(regs);
    break;

  case SYS_READDIR:
    sys_readdir(regs);
    break;

  default: {
    /* Bilinmeyen syscall numarası */
    uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
    vga_print("[SYSCALL] Bilinmeyen syscall: ", col_red);
    vga_print_num(syscall_num, col_red);
    vga_print("\n", col_red);
    break;
  }
  }
}
