/*
 * Gummy OS - Interrupt Descriptor Table (IDT) Uygulamasi
 *
 * IDT, CPU kesmeleri ve istisnalari olustiginda hangi fonksiyonun
 * cagrilacagini tanimlar.
 *
 * Ilk 32 girdi (0-31): CPU istisnaları (donanim hatalari)
 *   0  - Division by Zero (Sifira bolme)
 *   6  - Invalid Opcode (Gecersiz komut)
 *   8  - Double Fault (Cift hata)
 *   13 - General Protection Fault (Genel koruma hatasi)
 *   14 - Page Fault (Sayfa hatasi)
 *   ... ve digerleri
 *
 * Kalan girdiler (32-255): Donanim kesmeleri (IRQ) ve yazilim
 *   kesmeleri icin ayrilmistir (ileride PIC/APIC ile kullanilacak).
 */

#include "gdt_idt.h"
#include "ipc.h"
#include "syscall.h"
#include "task.h"
#include "vga.h"

/* ============================================================ */
/*                  IDT TABLOSU                                 */
/* ============================================================ */

/* 256 adet IDT girdisi (x86 maksimum kesme sayisi) */
static idt_entry_t idt_entries[256];

/* lidt komutu icin isaretci */
static idt_ptr_t idt_pointer;

/* ============================================================ */
/*              DAHILI: IDT GIRDISI AYARLA                      */
/* ============================================================ */

/*
 * idt_set_entry - Tek bir IDT girdisini doldurur.
 *
 * index     : IDT dizisindeki indeks (0-255)
 * base      : ISR fonksiyonunun bellekteki adresi
 * selector  : Kod segmenti secicisi (kernel code = 0x08)
 * type_attr : Tip ve ozellik bayraklari
 *             0x8E = Present, Ring 0, 32-bit Interrupt Gate
 *             0xEE = Present, Ring 3, 32-bit Interrupt Gate
 */
static void idt_set_entry(int index, uint32_t base, uint16_t selector,
                          uint8_t type_attr) {
  idt_entries[index].base_low = (uint16_t)(base & 0xFFFF);
  idt_entries[index].base_high = (uint16_t)((base >> 16) & 0xFFFF);
  idt_entries[index].selector = selector;
  idt_entries[index].zero = 0;
  idt_entries[index].type_attr = type_attr;
}

/* ============================================================ */
/*            CPU ISTISNA ISIMLERI (0-31)                        */
/* ============================================================ */

/*
 * Intel islemcilerin tanimladigi ilk 32 istisna.
 * fault_handler bu tabloyu kullanarak hata mesaji gosterir.
 */
static const char *exception_names[32] = {
    "Division By Zero",            /*  0 - #DE */
    "Debug",                       /*  1 - #DB */
    "Non-Maskable Interrupt",      /*  2 - NMI */
    "Breakpoint",                  /*  3 - #BP */
    "Overflow",                    /*  4 - #OF */
    "Bound Range Exceeded",        /*  5 - #BR */
    "Invalid Opcode",              /*  6 - #UD */
    "Device Not Available",        /*  7 - #NM */
    "Double Fault",                /*  8 - #DF */
    "Coprocessor Segment Overrun", /*  9       */
    "Invalid TSS",                 /* 10 - #TS */
    "Segment Not Present",         /* 11 - #NP */
    "Stack-Segment Fault",         /* 12 - #SS */
    "General Protection Fault",    /* 13 - #GP */
    "Page Fault",                  /* 14 - #PF */
    "Reserved",                    /* 15       */
    "x87 FPU Error",               /* 16 - #MF */
    "Alignment Check",             /* 17 - #AC */
    "Machine Check",               /* 18 - #MC */
    "SIMD Floating-Point",         /* 19 - #XM */
    "Virtualization Exception",    /* 20 - #VE */
    "Control Protection",          /* 21 - #CP */
    "Reserved",                    /* 22       */
    "Reserved",                    /* 23       */
    "Reserved",                    /* 24       */
    "Reserved",                    /* 25       */
    "Reserved",                    /* 26       */
    "Reserved",                    /* 27       */
    "Hypervisor Injection",        /* 28 - #HV */
    "VMM Communication",           /* 29 - #VC */
    "Security Exception",          /* 30 - #SX */
    "Reserved"                     /* 31       */
};

/*
 * fault_handler - Tum ISR stub'lari bu fonksiyonu cagrir.
 *
 * MİKROÇEKİRDEK İZOLASYONU:
 *   Eğer hata Ring 3'ten (User Mode) geldiyse:
 *     → Hatayı raporla, sistemi DURDURMADAN kernel'e geri dön.
 *   Eğer hata Ring 0'dan (Kernel) geldiyse:
 *     → Kritik hata, sistemi durdur.
 *
 * Ring tespiti: regs->cs'nin alt 2 biti (RPL):
 *   RPL = 0 → Kernel (Ring 0)
 *   RPL = 3 → User   (Ring 3)
 */

/* Kernel safe-point: fault handler bu fonksiyona yönlendirir */
extern void kernel_idle_loop(void);
extern uint8_t stack_top; /* boot.s: kernel yığın tepesi */

void fault_handler(isr_regs_t *regs) {
  uint8_t color_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
  uint8_t color_white = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
  uint8_t color_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
  uint8_t color_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t color_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  task_t *faulted_task;
  task_t *next_task;

  /* Hatanın geldiği Ring seviyesini belirle */
  uint8_t from_ring3 = (regs->cs & 0x03) == 3;

  vga_print("\n", color_red);

  if (from_ring3) {
    /* ============================================================ */
    /*  RING 3 HATASI — Kullanıcı modülü çöktü, sistem devam eder  */
    /* ============================================================ */

    vga_print("!!! KULLANICI MODULU COKTU !!!\n", color_red);
    vga_print("================================\n", color_red);

    /* Hata detayları */
    vga_print("  Kaynak      : Ring 3 (User Mode)\n", color_yellow);

    vga_print("  Istisna No  : ", color_yellow);
    vga_print_num(regs->int_no, color_white);
    vga_print("\n", color_white);

    vga_print("  Istisna Adi : ", color_yellow);
    if (regs->int_no < 32) {
      vga_print(exception_names[regs->int_no], color_white);
    } else {
      vga_print("Bilinmeyen", color_white);
    }
    vga_print("\n", color_white);

    vga_print("  Hata Kodu   : ", color_yellow);
    vga_print_hex(regs->err_code, color_white);
    vga_print("\n", color_white);

    vga_print("  EIP         : ", color_yellow);
    vga_print_hex(regs->eip, color_white);
    vga_print("\n", color_white);

    vga_print("  CS          : ", color_yellow);
    vga_print_hex(regs->cs, color_white);
    vga_print("  (RPL=3 → User Mode)\n", color_yellow);

    vga_print("  User ESP    : ", color_yellow);
    vga_print_hex(regs->user_esp, color_white);
    vga_print("\n", color_white);

    vga_print("================================\n", color_red);
    vga_print("[KERNEL] Modul sonlandirildi.\n", color_cyan);

    faulted_task = task_get_current();
    if (faulted_task && faulted_task->id != IPC_TASK_KERNEL) {
      (void)task_kill(faulted_task->id);
    }

    next_task = task_get_next_ready_user();
    if (next_task) {
      task_switch_context(next_task, regs);
      return;
    }

    /*
     * KURTARMA MEKANİZMASI:
     *
     * Ring 3'ten gelen bir istisna sırasında CPU otomatik olarak:
     *   1. Ring 0 yığınına (TSS.esp0) geçti
     *   2. User SS, ESP, EFLAGS, CS, EIP'yi bu yığına itti
     *   3. ISR stub pusha + int_no + err_code ekledi
     *
     * isr_common_stub'daki iret, yığındaki değerleri geri yükler.
     * Biz bu değerleri DEĞİŞTİREREK, iret'in Ring 0'a (kernel)
     * dönmesini sağlıyoruz:
     *
     *   regs->eip     = kernel_idle_loop (güvenli hedef)
     *   regs->cs      = 0x08 (Kernel Code Segment)
     *   regs->eflags  = IF açık (kesmeler devam etsin)
     *   regs->user_esp = kernel yığın tepesi (Ring 0'a dönüyoruz)
     *   regs->user_ss  = 0x10 (Kernel Data Segment)
     *
     * NOT: iret Ring 0→Ring 0 geçişinde user_esp/user_ss'i POP ETMEZ.
     * Bu nedenle, iret'in Ring 3→Ring 0 yapması için CS'nin RPL'si 0
     * olmalı. Ancak aynı ring'e dönüşte SS:ESP çekilmez.
     *
     * Daha güvenli yol: EFLAGS'ı temizle, kernel'e geri git.
     * Ama ISR stub'ımız Ring 3'ten geldiğinde user_esp/user_ss'i
     * yığında tutar, RPL=0 ile geri dönersek bunlar pop edilmez
     * ve yığın kayar. Bu yüzden farklı bir yaklaşım:
     *
     * Yığını düzeltmek yerine, doğrudan kernel context'e atlıyoruz.
     */

    /* Kernel'e güvenli dönüş: yığın çerçevesini yeniden yaz */
    task_set_current(task_get_by_id(IPC_TASK_KERNEL));
    regs->eip = (uint32_t)kernel_idle_loop;
    regs->cs = 0x08;      /* Kernel Code Segment */
    regs->eflags = 0x202; /* IF açık, Reserved bit 1 set */

    /*
     * Ring 3→Ring 0 geçişi: iret, SS:ESP'yi de pop edecek.
     * Kernel yığınını kullanması için bu değerleri de ayarlıyoruz.
     */
    regs->user_esp = (uint32_t)&stack_top;
    regs->user_ss = 0x10; /* Kernel Data Segment */

    /*
     * fault_handler'dan döndüğümüzde isr_common_stub:
     *   popa → yazmaçları geri yükle
     *   add $8, %esp → int_no + err_code atla
     *   iret → EIP=kernel_idle_loop, CS=0x08, EFLAGS=IF
     *        → SS=0x10, ESP=stack_top (Ring değişimi var)
     *
     * → CPU kernel modunda kernel_idle_loop'a atlar.
     * → Timer kesmeleri devam eder.
     */

  } else {
    /* ============================================================ */
    /*  RING 0 HATASI — Kernel çöktü, sistemi durdur               */
    /* ============================================================ */

    vga_print("!!! KERNEL ISTISNASI — KRITIK HATA !!!\n", color_red);
    vga_print("================================\n", color_red);

    vga_print("  Kaynak      : Ring 0 (Kernel Mode)\n", color_yellow);

    vga_print("  Istisna No  : ", color_yellow);
    vga_print_num(regs->int_no, color_white);
    vga_print("\n", color_white);

    vga_print("  Istisna Adi : ", color_yellow);
    if (regs->int_no < 32) {
      vga_print(exception_names[regs->int_no], color_white);
    } else {
      vga_print("Bilinmeyen", color_white);
    }
    vga_print("\n", color_white);

    vga_print("  Hata Kodu   : ", color_yellow);
    vga_print_hex(regs->err_code, color_white);
    vga_print("\n", color_white);

    vga_print("  EIP         : ", color_yellow);
    vga_print_hex(regs->eip, color_white);
    vga_print("\n", color_white);

    vga_print("  CS          : ", color_yellow);
    vga_print_hex(regs->cs, color_white);
    vga_print("\n", color_white);

    vga_print("  EFLAGS      : ", color_yellow);
    vga_print_hex(regs->eflags, color_white);
    vga_print("\n", color_white);

    vga_print("================================\n", color_red);
    vga_print("Sistem durduruldu.\n", color_red);

    while (1) {
      __asm__ volatile("cli; hlt");
    }
  }
}

/* ============================================================ */
/*                  IDT BASLATMA                                */
/* ============================================================ */

/*
 * init_idt - IDT tablosunu olusturur ve islemciye yukler.
 *
 * 1. Tum 256 girdiyi sifirla
 * 2. Ilk 32 CPU istisnasini kaydet (isr0-isr31)
 * 3. lidt komutu ile IDT'yi yukle
 */
void init_idt(void) {
  /* IDT pointer'i ayarla */
  idt_pointer.limit = (sizeof(idt_entry_t) * 256) - 1;
  idt_pointer.base = (uint32_t)&idt_entries;

  /* Tum girdileri sifirla */
  for (int i = 0; i < 256; i++) {
    idt_set_entry(i, 0, 0, 0);
  }

  /*
   * Ilk 32 CPU istisnasini kaydet.
   *
   * 0x08 = Kernel Code Segment secicisi
   * 0x8E = Present(1), Ring 0(00), 32-bit Interrupt Gate(0E)
   *
   * Interrupt Gate: CPU kesmeleri otomatik devre disi birakir (cli)
   * boylece iç içe kesme olusmasini onler.
   */
  idt_set_entry(0, (uint32_t)isr0, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(1, (uint32_t)isr1, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(2, (uint32_t)isr2, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(3, (uint32_t)isr3, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(4, (uint32_t)isr4, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(5, (uint32_t)isr5, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(6, (uint32_t)isr6, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(7, (uint32_t)isr7, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(8, (uint32_t)isr8, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(9, (uint32_t)isr9, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(10, (uint32_t)isr10, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(11, (uint32_t)isr11, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(12, (uint32_t)isr12, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(13, (uint32_t)isr13, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(14, (uint32_t)isr14, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(15, (uint32_t)isr15, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(16, (uint32_t)isr16, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(17, (uint32_t)isr17, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(18, (uint32_t)isr18, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(19, (uint32_t)isr19, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(20, (uint32_t)isr20, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(21, (uint32_t)isr21, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(22, (uint32_t)isr22, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(23, (uint32_t)isr23, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(24, (uint32_t)isr24, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(25, (uint32_t)isr25, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(26, (uint32_t)isr26, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(27, (uint32_t)isr27, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(28, (uint32_t)isr28, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(29, (uint32_t)isr29, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(30, (uint32_t)isr30, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(31, (uint32_t)isr31, GDT_KERNEL_CODE_SEG, 0x8E);

  /*
   * IRQ 0-15: Donanım Kesmeleri
   * PIC remap sonrası IRQ 0-7 → IDT 32-39, IRQ 8-15 → IDT 40-47
   * 0x8E = Present(1), Ring 0, 32-bit Interrupt Gate
   */
  idt_set_entry(32, (uint32_t)irq0, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(33, (uint32_t)irq1, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(34, (uint32_t)irq2, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(35, (uint32_t)irq3, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(36, (uint32_t)irq4, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(37, (uint32_t)irq5, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(38, (uint32_t)irq6, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(39, (uint32_t)irq7, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(40, (uint32_t)irq8, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(41, (uint32_t)irq9, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(42, (uint32_t)irq10, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(43, (uint32_t)irq11, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(44, (uint32_t)irq12, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(45, (uint32_t)irq13, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(46, (uint32_t)irq14, GDT_KERNEL_CODE_SEG, 0x8E);
  idt_set_entry(47, (uint32_t)irq15, GDT_KERNEL_CODE_SEG, 0x8E);

  /*
   * int 0x80: Sistem Çağrısı (Syscall) Girişi
   *
   * 0xEE = Present(1), DPL=3(11), 32-bit Interrupt Gate(0E)
   * DPL=3 → Ring 3 (User Mode) kodunun "int $0x80" ile çağırmasına izin verir.
   * Diğer tüm IDT girişleri DPL=0 (0x8E) olduğundan Ring 3'ten çağrılamaz.
   *
   * isr128 (interrupts.s) → syscall_common_stub → syscall_handler (syscall.c)
   */
  idt_set_entry(128, (uint32_t)isr128, GDT_KERNEL_CODE_SEG, 0xEE);

  /*
   * Assembly fonksiyonu: IDT'yi lidt ile yukle.
   * Bu noktadan sonra istisnalar yakalanabilir.
   */
  idt_flush((uint32_t)&idt_pointer);
}

/* ============================================================ */
/*              IRQ DISPATCH (Donanım Kesme Dağıtıcı)           */
/* ============================================================ */

/* IRQ 0-15 için kayıtlı handler'ların tablosu */
static irq_handler_t irq_handlers[16];

/*
 * irq_register - IRQ numarasına bir C handler callback'i kaydet.
 *
 * irq_num : 0-15 arası IRQ numarası
 * handler : Çağrılacak fonksiyon
 */
void irq_register(uint8_t irq_num, irq_handler_t handler) {
  if (irq_num < 16) {
    irq_handlers[irq_num] = handler;
  }
}

/*
 * irq_dispatch - irq_common_stub'dan çağrılır.
 *
 * 1. IRQ numarasını hesapla (int_no - 32)
 * 2. Kayıtlı handler varsa çağır
 * 3. PIC'e EOI (End of Interrupt) gönder
 *    Slave IRQ ise her iki PIC'e de EOI gerekir
 */
void irq_dispatch(isr_regs_t *regs) {
  uint8_t irq_num = (uint8_t)(regs->int_no - 32);
  uint32_t target_task = syscall_irq_get_subscriber(irq_num);
  
  /* PS/2 Kesme Yonlendirmesi (Klavye=1, Fare=12) */
  if (irq_num == 1 || irq_num == 12) {
    uint8_t data;
    __asm__ volatile("inb %1, %0" : "=a"(data) : "Nd"((uint16_t)0x60));

    if (target_task != IRQ_SUBSCRIBER_NONE) {
      message_t irq_msg;
      task_t *target = task_get_by_id(target_task);
      int was_blocked = (target && target->state == TASK_BLOCKED) ? 1 : 0;

      irq_msg.sender_id = IPC_TASK_KERNEL;
      irq_msg.type = MSG_HARDWARE_IRQ;
      irq_msg.data1 = (uint32_t)irq_num;
      irq_msg.data2 = (uint32_t)data;

      if (task_mailbox_send(target_task, &irq_msg) == 0 && was_blocked) {
        scheduler_preempt(target, regs);
      }
    }
  } else {
    /* Diger kesmeler (Timer vb.) */
    if (irq_num < 16 && irq_handlers[irq_num]) {
      irq_handlers[irq_num]((void *)regs);
    }
    
    /* Genel IPC yonlendirme (E1000 vb. icin ileride) */
    if (target_task != IRQ_SUBSCRIBER_NONE && irq_num != 0) {
      message_t irq_msg;
      task_t *target = task_get_by_id(target_task);
      int was_blocked = (target && target->state == TASK_BLOCKED) ? 1 : 0;
      
      irq_msg.sender_id = IPC_TASK_KERNEL;
      irq_msg.type = MSG_HARDWARE_IRQ;
      irq_msg.data1 = (uint32_t)irq_num;
      irq_msg.data2 = 0;
      
      if (task_mailbox_send(target_task, &irq_msg) == 0 && was_blocked) {
        scheduler_preempt(target, regs);
      }
    }
  }

  /* Master/Slave EOI */
  if (irq_num >= 8) {
    __asm__ volatile("outb %0, %1" : : "a"((uint8_t)0x20), "Nd"((uint16_t)0xA0));
  }
  __asm__ volatile("outb %0, %1" : : "a"((uint8_t)0x20), "Nd"((uint16_t)0x20));
}
