/*
 * Gummy OS - Sistem Çağrısı (Syscall) Başlık Dosyası
 *
 * int 0x80 tabanlı syscall mekanizması.
 * Ring 3 (User Mode) → Ring 0 (Kernel) güvenli iletişim.
 *
 * Syscall Tablosu:
 *   EAX = 1 : sys_print  — EBX: string adresi, ECX: VGA renk
 *   EAX = 2 : sys_exit   — Görevi sonlandır, kernel'e dön
 *   EAX = 3 : sys_send   — EBX: hedef task ID, ECX: message_t*
 *   EAX = 4 : sys_recv   — EBX: message_t* (mesaj gelene kadar bekler)
 *   EAX = 5 : sys_inb    — EBX: port numarasi, EAX: okunan byte
 *   EAX = 6 : sys_outb   — EBX: port numarasi, ECX: yazilacak byte
 *   EAX = 7 : sys_irq_subscribe — EBX: IRQ numarasi
 *   EAX = 8 : sys_get_mem_info  — EBX: mem_info_t* (toplam/kullanim)
 *   EAX = 9 : sys_get_task_info — EBX: gorev indeksi, ECX: task_info_t*
 *   EAX = 10: sys_clear_screen  — Ekrani temizle, imleci sifirla
 *   EAX = 11: sys_kill_task     — EBX: hedef task ID, EAX=1 basari / 0 hata
 *   EAX = 12: sys_get_initrd_addr — EBX: 0 veya modul indeksi, EAX=adres
 *   EAX = 13: sys_exec          — EBX: ELF baslangic adresi, ECX: gorev adi
 *   EAX = 14: sys_wait          — EBX: beklenen task ID
 *   EAX = 15: sys_inw          — EBX: port numarasi, EAX: okunan 16-bit veri
 *   EAX = 16: sys_outw         — EBX: port numarasi, ECX: yazilacak 16-bit veri
 *   EAX = 17: sys_get_vbe_info — EBX: vbe_info_t*
 *   EAX = 24: sys_set_mouse_pos — EBX: x, ECX: y
 *   EAX = 25: sys_gfx_swap      — Ekran tamponunu tazele
 *   EAX = 26: sys_kill          — EBX: task_id (Gorevi sonlandir)
 *   EAX = 27: sys_yield         — Gönüllü CPU bırak
 */

#ifndef SYSCALL_H
#define SYSCALL_H

#include <stdint.h>
#include "gdt_idt.h"

/* ============================================================ */
/*                  SYSCALL NUMARALARI                          */
/* ============================================================ */

#define SYS_PRINT 1 /* EBX: string adresi, ECX: renk byte'ı */
#define SYS_EXIT  2 /* Görevi sonlandır                      */
#define SYS_SEND  3 /* EBX: hedef task ID, ECX: message_t*   */
#define SYS_RECV  4 /* EBX: message_t*                       */
#define SYS_INB   5 /* EBX: port, EAX: okunan byte           */
#define SYS_OUTB  6 /* EBX: port, ECX: yazilacak byte        */
#define SYS_IRQ_SUBSCRIBE 7 /* EBX: IRQ numarasi                 */
#define SYS_GET_MEM_INFO  8 /* EBX: mem_info_t* adres            */
#define SYS_GET_TASK_INFO 9 /* EBX: indeks, ECX: task_info_t*    */
#define SYS_CLEAR_SCREEN 10 /* Ekrani temizle                    */
#define SYS_KILL_TASK    11 /* EBX: hedef task ID                */
#define SYS_GET_INITRD_ADDR 12 /* EBX: 0 veya modul indeksi, EAX=adres */
#define SYS_EXEC         13 /* EBX: ELF baslangic adresi, ECX: isim */
#define SYS_WAIT         14 /* EBX: beklenen task ID             */
#define SYS_INW          15 /* EBX: port, EAX: okunan 16-bit veri */
#define SYS_OUTW         16 /* EBX: port, ECX: yazilacak 16-bit veri */
#define SYS_GET_VBE_INFO 17 /* EBX: vbe_info_t* adresi            */
#define SYS_NET_INFO     18 /* EBX: net_info_t* adresi             */
#define SYS_NIC_STATUS   19 /* EBX: nic_status_t* adresi           */
#define SYS_NET_SEND     20 /* EBX: buffer adresi, ECX: uzunluk    */
#define SYS_NET_RECV     21 /* EBX: buffer adresi, ECX: max uzunluk, EAX: okunan */
#define SYS_ARP_QUERY    22 /* EBX: IP adresi(u32), ECX: mac_out[6], EAX: 1/0   */
#define SYS_GET_TICKS    23 /* EAX: mevcut tick sayaci                            */
#define SYS_SET_MOUSE_POS 24 /* EBX: x, ECX: y                                     */
#define SYS_GFX_SWAP      25 /* Ekran tamponunu tazele                             */
#define SYS_KILL          26 /* EBX: task_id                                       */
#define SYS_YIELD         27 /* Gönüllü CPU bırak                                 */
#define SYS_OPEN          28 /* EBX: char *filename, EAX: fd */
#define SYS_READ          29 /* EBX: fd, ECX: offset, EDX: size, ESI: buffer, EAX: read_bytes */
#define SYS_CLOSE         30 /* EBX: fd */
#define SYS_READDIR       31 /* EBX: fd, ECX: index, EDX: struct dirent *user_buf, EAX: 1/0 */

#define IRQ_SUBSCRIBER_NONE 0xFFFFFFFFu

/* ============================================================ */
/*                  FONKSIYON PROTOTİPLERİ                     */
/* ============================================================ */

/*
 * syscall_handler - int 0x80 kesme işleyicisi.
 *
 * interrupts.s'deki syscall_common_stub tarafından çağrılır.
 * regs->eax'taki syscall numarasına göre uygun fonksiyonu dispatch eder.
 *
 * Parametreler isr_regs_t yapısı üzerinden alınır:
 *   regs->eax : Syscall numarası
 *   regs->ebx : 1. parametre (string adresi vb.)
 *   regs->ecx : 2. parametre (renk vb.)
 */
void syscall_handler(isr_regs_t *regs);

/* IRQ dispatch tarafi icin syscall.c abonelik tablosu erisimi. */
uint32_t syscall_irq_get_subscriber(uint8_t irq_num);

#endif /* SYSCALL_H */
