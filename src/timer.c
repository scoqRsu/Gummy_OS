/*
 * Gummy OS - Timer Sürücüsü (PIT 8253/8254 + PIC 8259A)
 *
 * Başlatma sırası:
 *   1. pic_remap() → IRQ 0-7'yi INT 32-39'a, IRQ 8-15'i INT 40-47'ye taşı
 *   2. timer_init() → PIT'i 100Hz'e ayarla
 *   3. IDT'de IRQ 0 → timer_callback bağla
 *   4. sti → kesmeleri etkinleştir
 */

#include "timer.h"
#include "task.h"

/* kernel.c */
extern void kernel_ipc_poll(void);

/* ============================================================ */
/*                  GLOBAL SAYAÇ                                */
/* ============================================================ */

/* Sistem başlatılmasından bu yana geçen tik sayısı */
static volatile uint32_t tick_count = 0;

/* ============================================================ */
/*              PORT I/O YARDIMCI FONKSIYONlari                */
/* ============================================================ */

/* 8-bit değeri I/O portuna yaz */
static inline void outb(uint16_t port, uint8_t value) {
  __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

/* 8-bit değeri I/O portundan oku */
static inline uint8_t inb(uint16_t port) {
  uint8_t ret;
  __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
  return ret;
}

/* Kısa I/O gecikme: "jmp $+2" kopyası → yaklaşık 1-4 µs bekle */
static inline void io_wait(void) {
  outb(0x80, 0); /* 0x80 portu: POST kodları için debug portu, zararsız */
}

/* ============================================================ */
/*                  PIC REMAP (8259A)                           */
/* ============================================================ */

/*
 * pic_remap - 8259A PIC'i yeniden programlar.
 *
 * x86'nın varsayılan IRQ vektörleri (0-15), CPU'nun donanım istisnalarıyla
 * (0-31) çakışır. Bu yüzden IRQ'ları daha yüksek INT numaralarına taşırız:
 *
 *   IRQ 0-7  (Master PIC): INT 0x20-0x27 (32-39)
 *   IRQ 8-15 (Slave  PIC): INT 0x28-0x2F (40-47)
 *
 * Başlatma dizisi (ICW = Initialization Command Word):
 *   ICW1 → her iki PIC'e "başlat, cascade mod, ICW4 gerekli" komutunu gönder
 *   ICW2 → vektör ofsetlerini ver
 *   ICW3 → cascade bağlantısını tanımla
 *   ICW4 → 8086 modunu seç
 */
void pic_remap(void) {
  /* Mevcut maske değerlerini kaydet */
  uint8_t mask1 = inb(PIC1_DATA);
  uint8_t mask2 = inb(PIC2_DATA);

  /* ICW1: Her iki PIC'i başlat */
  outb(PIC1_COMMAND, PIC_ICW1);
  io_wait();
  outb(PIC2_COMMAND, PIC_ICW1);
  io_wait();

  /* ICW2: Vektör ofsetleri */
  outb(PIC1_DATA, PIC_MASTER_OFFSET); /* Master: IRQ 0-7 → INT 32-39 */
  io_wait();
  outb(PIC2_DATA, PIC_SLAVE_OFFSET); /* Slave:  IRQ 8-15 → INT 40-47 */
  io_wait();

  /* ICW3: Cascade konfigürasyonu */
  outb(PIC1_DATA, 0x04); /* Master: slave IRQ 2 hattında bağlı */
  io_wait();
  outb(PIC2_DATA, 0x02); /* Slave: cascade kimliği = 2 */
  io_wait();

  /* ICW4: 8086 modu */
  outb(PIC1_DATA, PIC_ICW4);
  io_wait();
  outb(PIC2_DATA, PIC_ICW4);
  io_wait();

  /* Orijinal maskeleri geri yükle */
  outb(PIC1_DATA, mask1);
  outb(PIC2_DATA, mask2);
}

/*
 * pic_unmask_irq - Belirtilen IRQ hattinin PIC maskesini kaldirir.
 *
 * IRQ 0-7  → Master PIC (port 0x21)
 * IRQ 8-15 → Slave  PIC (port 0xA1)
 *
 * Slave IRQ'lar icin master PIC'teki cascade hatti (IRQ 2) de
 * otomatik olarak acilir; aksi halde slave kesmeler CPU'ya ulasamaz.
 */
void pic_unmask_irq(uint8_t irq_num) {
  if (irq_num >= 16)
    return;

  if (irq_num < 8) {
    /* Master PIC: IRQ 0-7 */
    uint8_t mask = inb(PIC1_DATA);
    mask &= ~(1u << irq_num);
    outb(PIC1_DATA, mask);
  } else {
    /* Slave PIC: IRQ 8-15 */
    uint8_t slave_irq = irq_num - 8;
    uint8_t mask = inb(PIC2_DATA);
    mask &= ~(1u << slave_irq);
    outb(PIC2_DATA, mask);

    /* Master PIC'teki cascade hatti (IRQ 2) de acik olmali */
    uint8_t master_mask = inb(PIC1_DATA);
    master_mask &= ~(1u << 2);
    outb(PIC1_DATA, master_mask);
  }
}

/* ============================================================ */
/*                  PIT YAPILANDIRMA                            */
/* ============================================================ */

/*
 * timer_init - PIT'i 100Hz frekansında çalışacak şekilde yapılandırır.
 *
 * PIT Komut Byte (0x43'e gönderilir):
 *   Bit 7-6 : 00 = Kanal 0 seç
 *   Bit 5-4 : 11 = Lo/Hi byte sırasıyla gönder
 *   Bit 3-1 : 010 = Mod 2 (Rate Generator / Frekans Bölücü)
 *   Bit 0   : 0 = Binary sayma
 *   → 0x34
 *
 * Bölen hesabı:
 *   divisor = PIT_BASE_HZ / TIMER_HZ = 1193182 / 100 = 11932
 */
void timer_init(void) {
  uint16_t divisor = (uint16_t)(PIT_BASE_HZ / TIMER_HZ);

  /* Kanal 0, Lo/Hi, Mod 2 (Rate Generator), Binary */
  outb(PIT_COMMAND, 0x34);

  /* Bölen değerini lo byte → hi byte sırasıyla gönder */
  outb(PIT_CHANNEL0, (uint8_t)(divisor & 0xFF));
  outb(PIT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFF));
}

/* ============================================================ */
/*                  TIMER CALLBACK                              */
/* ============================================================ */

/*
 * timer_callback - Her timer IRQ (100Hz) tetiklendiğinde çağrılır.
 *
 * Bu fonksiyon scheduler (görev zamanlayıcısı) tarafından da çağrılabilir.
 * isr_regs_t* regs: Kesme anındaki CPU durumu (context switch için).
 */
void timer_callback(void *regs_ptr) {
  tick_count++;

  /* IRQ path'ini hafif tut: mailbox bos ise IPC poll yapma. */
  if (task_mailbox_has_message(IPC_TASK_KERNEL)) {
    kernel_ipc_poll();
  }

  /* Zamanlayiciyi timer IRQ'inda calistir. */
  scheduler((isr_regs_t *)regs_ptr);
}

/* ============================================================ */
/*                  YARDIMCI FONKSIYONLAR                       */
/* ============================================================ */

uint32_t timer_get_ticks(void) { return tick_count; }

/*
 * timer_sleep_ms - Yaklaşık ms milisaniye bekler.
 * Busy-wait: timeout dolana kadar döngüde tik sayar.
 * Gerçek bir işletim sisteminde uyku kuyruğu kullanılır.
 */
void timer_sleep_ms(uint32_t ms) {
  uint32_t ticks_needed = (ms * TIMER_HZ) / 1000;
  if (ticks_needed == 0)
    ticks_needed = 1;
  uint32_t start = tick_count;
  while ((tick_count - start) < ticks_needed) {
    __asm__ volatile("hlt");
  }
}
