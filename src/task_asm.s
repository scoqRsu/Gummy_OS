/*
 * Gummy OS - Ring 3 Assembly: switch_to_user_mode
 *
 * iret komutu ile işlemciyi Ring 0'dan Ring 3'e düşürür.
 *
 * iret yığın beklentisi (üstten alta):
 *   [ESP+16] SS     — User Data Segment (0x23 = GDT[4] | RPL 3)
 *   [ESP+12] ESP    — User Mode yığın işaretçisi
 *   [ESP+ 8] EFLAGS — IF (Interrupt Flag) açık olmalı
 *   [ESP+ 4] CS     — User Code Segment (0x1B = GDT[3] | RPL 3)
 *   [ESP+ 0] EIP    — User Mode giriş noktası (fonksiyon adresi)
 *
 * Segment seçici hesaplama:
 *   GDT_USER_CODE_SEG (0x18) | RPL 3 = 0x18 | 0x03 = 0x1B
 *   GDT_USER_DATA_SEG (0x20) | RPL 3 = 0x20 | 0x03 = 0x23
 */

.code32
.section .text

.global switch_to_user_mode
.type switch_to_user_mode, @function

/*
 * switch_to_user_mode(uint32_t entry_point, uint32_t user_stack)
 *
 * Parametreler:
 *   4(%esp) = User Mode giriş noktası (EIP)
 *   8(%esp) = User Mode yığın adresi  (ESP)
 *
 * Bu fonksiyondan dönüş YOKTUR — iret ile Ring 3'e atlar.
 */
switch_to_user_mode:
    /* Parametreleri al */
    mov 4(%esp), %ecx       /* ECX = User EIP (giriş noktası)     */
    mov 8(%esp), %edx       /* EDX = User ESP (kullanıcı yığını)   */

    /* Veri segment yazmaçlarını User Data seg'e ayarla */
    mov $0x23, %ax          /* 0x23 = GDT_USER_DATA_SEG | RPL 3    */
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs

    /*
     * iret için yığını hazırla:
     * iret şu sırayla pop eder: EIP, CS, EFLAGS, ESP, SS
     * Biz ters sırada push ediyoruz.
     */

    /* SS = User Data Segment (0x23) */
    push $0x23

    /* ESP = User Mode yığın adresi */
    push %edx

    /* EFLAGS: IF (Interrupt Flag, bit 9) açık olmalı
     * ki kullanıcı modunda kesmeler çalışsın.
     * 0x200 = IF biti set */
    pushf
    pop %eax
    or $0x200, %eax         /* IF bitini aç                        */
    push %eax

    /* CS = User Code Segment (0x1B = 0x18 | 3) */
    push $0x1B

    /* EIP = Kullanıcı fonksiyonunun adresi */
    push %ecx

    /* Ring 3'e atla! Bu noktadan sonra kod Ring 3'te çalışır.
     * CPU, SS:ESP, EFLAGS, CS:EIP'yi yığından pop eder.
     * RPL=3 olduğu için Ring 3'e geçiş gerçekleşir. */
    iret
