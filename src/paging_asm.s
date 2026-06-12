/*
 * Gummy OS - x86 Sayfalama (Paging) Assembly Fonksiyonları
 *
 * CR0 ve CR3 yazmaçları normal C kodu ile değiştirilemez.
 * Bu dosya, sayfalama aktivasyonu için gereken minimal
 * Assembly fonksiyonlarını sağlar.
 *
 * Fonksiyonlar:
 *   paging_load_cr3 : CR3 = Page Directory fiziksel adresi
 *   paging_enable   : CR0.PG bitini 1 yap (sayfalamayı aç)
 *   paging_get_cr0  : CR0'ın mevcut değerini döndür
 */

.code32
.section .text

/* ============================================================ */
/*                  CR3 YÜKLEME                                 */
/* ============================================================ */

.global paging_load_cr3
.type paging_load_cr3, @function

/*
 * paging_load_cr3 - CR3 yazmacına Page Directory adresini yükler.
 *
 * CR3 = Page Directory'nin fiziksel adresi.
 * CR3'ün alt 12 biti bayrak alanıdır:
 *   bit 3: PWT (Page-level write-through)
 *   bit 4: PCD (Page-level cache disable)
 * Biz sıfır (varsayılan) kullanıyoruz → adres 4KB hizalı olmalı.
 *
 * CR3'e yazıldığında TLB (Translation Lookaside Buffer)
 * otomatik olarak temizlenir.
 *
 * Parametre: 4(%esp) = Page Directory'nin fiziksel adresi
 */
paging_load_cr3:
    mov 4(%esp), %eax     /* Parametre: page directory adresi       */
    mov %eax, %cr3        /* CR3'e yaz → TLB otomatik temizlenir   */
    ret

/* ============================================================ */
/*                  SAYFALAMA AKTİVASYONU                       */
/* ============================================================ */

.global paging_enable
.type paging_enable, @function

/*
 * paging_enable - CR0'ın bit 31 (PG = Paging) bitini aktif eder.
 *
 * Bu komuttan sonra tüm bellek erişimleri sayfa tablosu üzerinden
 * çevirilir. Bu yüzden çağrılmadan önce tablolar eksiksiz
 * hazırlanmış olmalıdır, aksi hâlde Page Fault oluşur.
 *
 * Ayrıca CR0.WP (bit 16 = Write Protect) de aktif edilir:
 * Bu, kernel kodunun da salt okunur sayfalara yazmasını engeller
 * (güvenlik için iyi pratik).
 */
paging_enable:
    mov %cr0, %eax
    or  $0x80010000, %eax  /* bit 31 (PG) + bit 16 (WP) aç        */
    mov %eax, %cr0
    ret

/* ============================================================ */
/*                  CR0 OKUMA                                   */
/* ============================================================ */

.global paging_get_cr0
.type paging_get_cr0, @function

/*
 * paging_get_cr0 - CR0'ın mevcut değerini döndürür.
 * C kodu tarafından sayfalama durumunu doğrulamak için kullanılır.
 */
paging_get_cr0:
    mov %cr0, %eax        /* Dönüş değeri EAX'te                   */
    ret
