/*
 * Gummy OS - Timer (PIT 8253/8254) Baslik Dosyasi
 *
 * PIT (Programmable Interval Timer), IRQ 0 üzerinden periyodik kesmeler üretir.
 * Bu kesmeler görev zamanlayıcısının (scheduler) temelini oluşturur.
 *
 * Donanım:
 *   PIT Kanal 0: IRQ 0 → (PIC remapping sonrası) INT 32
 *   Temel frekans: 1193182 Hz
 *   Bölen: 1193182 / 100 ≈ 11932 → 100 Hz (her 10ms'de bir kesme)
 */

#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

/* ============================================================ */
/*                  PIT PORT ADRESLERI                          */
/* ============================================================ */

#define PIT_CHANNEL0 0x40 /* Kanal 0 veri portu (IRQ 0 zaman sayacı) */
#define PIT_CHANNEL1 0x41 /* Kanal 1 (kullanılmıyor)                 */
#define PIT_CHANNEL2 0x42 /* Kanal 2 (hoparlör)                      */
#define PIT_COMMAND 0x43  /* PIT komut/mod kayıt portu               */

/* PIT giriş frekansı (Hz) */
#define PIT_BASE_HZ 1193182

/* Hedef timer frekansı (Hz): 1000Hz = saniyede 1000 tik = 1ms/tik */
#define TIMER_HZ 1000

/* ============================================================ */
/*                  PIC PORT ADRESLERI                          */
/* ============================================================ */

/* 8259A PIC: Master (Birincil) */
#define PIC1_COMMAND 0x20 /* Master PIC komut portu   */
#define PIC1_DATA 0x21    /* Master PIC veri/maske    */

/* 8259A PIC: Slave (İkincil) */
#define PIC2_COMMAND 0xA0 /* Slave PIC komut portu    */
#define PIC2_DATA 0xA1    /* Slave PIC veri/maske     */

/* PIC komutları */
#define PIC_EOI 0x20  /* End of Interrupt (kesme bitti bildirimi) */
#define PIC_ICW1 0x11 /* Başlatma komutu (cascade + ICW4 gerekli) */
#define PIC_ICW4 0x01 /* 8086 modunda çalış                       */

/*
 * PIC remap ofsetleri:
 *   IRQ 0-7  → INT 32-39  (master)
 *   IRQ 8-15 → INT 40-47  (slave)
 * (varsayılan 0-15 ofsetleri CPU istisnalarıyla çakışırdı)
 */
#define PIC_MASTER_OFFSET 0x20 /* 32 */
#define PIC_SLAVE_OFFSET 0x28  /* 40 */

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/* PIC ve PIT başlatma (pic_init ardından pit_init çağrılır) */
void pic_remap(void);
void timer_init(void);

/* Belirtilen IRQ hattinin PIC maskesini kaldirir (IRQ'yu aktif eder) */
void pic_unmask_irq(uint8_t irq_num);

/* Toplam tik sayısını döndür */
uint32_t timer_get_ticks(void);

/* Yaklaşık ms cinsinden bekle (busy wait) */
void timer_sleep_ms(uint32_t ms);

/* IRQ 0 handler — irq_register(0, timer_callback) ile kaydedilir */
void timer_callback(void *regs);

#endif /* TIMER_H */
