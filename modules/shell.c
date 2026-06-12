/*
 * Gummy OS - Ilk Shell Modulu
 *
 * Standart C kutuphanesi kullanilmaz.
 * Girisler keyboard modulunden IPC ile gelir.
 *
 * Desteklenen komutlar:
 *   help  - Komut listesi
 *   ping  - pong cevabi
 *   free  - Bellek kullanim bilgisi (sys_get_mem_info)
 *   ps    - Calisma gorevleri tablosu (sys_get_task_info)
 *   date  - RTC uzerinden tarih ve saati oku
 *   clear - Ekrani temizle
 *   kill  - Verilen gorev kimligini sonlandir
 *
 */

#include "../src/ipc.h"
#include "../src/gummy_api.h"

static void sys_print(const char *str, unsigned int color);

#define SYS_PRINT 1
#define SYS_RECV  4
#define SYS_INB   5
#define SYS_OUTB  6
#define SYS_CLEAR_SCREEN 10
#define SYS_KILL_TASK 11
#define SYS_GET_INITRD_ADDR 12
#define SYS_EXEC 13
#define SYS_WAIT 14
#define SYS_NET_INFO 18
#define SYS_NIC_STATUS 19
#define SYS_NET_SEND 20
#define SYS_NET_RECV 21
#define SYS_ARP_QUERY 22
#define SYS_GET_TICKS 23
#define SYS_OPEN      28
#define SYS_CLOSE     30
#define SYS_READDIR   31

/* Kullanici alani dirent yapisi (kernel vfs.h ile ayni duzen) */
typedef struct {
  char name[128];
  unsigned int inode;
} shell_dirent_t;

#define VGA_COLOR_WHITE_ON_BLACK  0x0F
#define VGA_COLOR_CYAN_ON_BLACK   0x0B
#define VGA_COLOR_YELLOW_ON_BLACK 0x0E
#define VGA_COLOR_GREEN_ON_BLACK  0x0A
#define VGA_COLOR_RED_ON_BLACK    0x0C

typedef struct {
    uint8_t  dest_mac[6];
    uint8_t  src_mac[6];
    uint16_t eth_type; /* Big Endian */
    uint16_t htype;
    uint16_t ptype;
    uint8_t  hlen;
    uint8_t  plen;
    uint16_t opcode;
    uint8_t  sender_mac[6];
    uint8_t  sender_ip[4];
    uint8_t  target_mac[6];
    uint8_t  target_ip[4];
} __attribute__((packed)) arp_packet_raw_t;

static uint16_t htons(uint16_t hostshort) {
    return (uint16_t)(((hostshort & 0xFFu) << 8) | ((hostshort & 0xFF00u) >> 8));
}

static uint16_t ntohs(uint16_t netshort) {
    return (uint16_t)(((netshort & 0xFFu) << 8) | ((netshort & 0xFF00u) >> 8));
}

typedef struct {
  char filename[100];
  char mode[8];
  char uid[8];
  char gid[8];
  char size[12];
  char mtime[12];
  char chksum[8];
  char typeflag;
  char padding[355];
} tar_header_t;
static uint32_t fs_start = 0u;

static char *uint_to_dec(unsigned int val, char *buf);

static void print_prompt(void) {
  sys_print("GummyOS> ", VGA_COLOR_WHITE_ON_BLACK);
}

/* ============================================================ */
/*                  SYSCALL SARMALAYICILARI                     */
/* ============================================================ */

/* EAX=1: sys_print — EBX: str, ECX: color */
static void sys_print(const char *str, unsigned int color) {
  __asm__ volatile(
      "int $0x80\n"
      :
      : "a"(1), "b"(str), "c"(color)
      : "memory", "cc");
}

static unsigned int sys_recv(message_t *msg) {
  unsigned int ret;
  __asm__ volatile(
      "mov $4, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(msg)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static uint8_t sys_inb(uint16_t port) {
  uint32_t ret;
  __asm__ volatile(
      "mov $5, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"((uint32_t)port)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return (uint8_t)ret;
}

static void sys_outb(uint16_t port, uint8_t value) {
  __asm__ volatile(
      "mov $6, %%eax\n"
      "mov %0, %%ebx\n"
      "mov %1, %%ecx\n"
      "int $0x80\n"
      :
      : "r"((uint32_t)port), "r"((uint32_t)value)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
}


/* EAX=2: sys_cls — EBX: color */
static void sys_cls(unsigned int color) {
  __asm__ volatile(
      "int $0x80\n"
      :
      : "a"(2), "b"(color)
      : "memory", "cc");
}

/* EAX=8: sys_get_mem_info — EBX: mem_info_t* */
static void sys_get_mem_info(mem_info_t *info) {
  __asm__ volatile(
      "mov $8, %%eax\n"
      "mov %0, %%ebx\n"
      "int $0x80\n"
      :
      : "r"(info)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
}

/* EAX=9: sys_get_task_info — EBX: indeks, ECX: task_info_t* */
static unsigned int sys_get_task_info(unsigned int index, task_info_t *info) {
  unsigned int ret;
  __asm__ volatile(
      "mov $9, %%eax\n"
      "mov %1, %%ebx\n"
      "mov %2, %%ecx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(index), "r"(info)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static int sys_send_msg(unsigned int target_id, const message_t *msg) {
  int ret;
  __asm__ volatile(
      "int $0x80\n"
      : "=a"(ret)
      : "a"(18), "b"(target_id), "c"(msg)
      : "memory", "cc");
  return ret;
}

static void sys_clear_screen(void) {
  __asm__ volatile(
      "mov $10, %%eax\n"
      "int $0x80\n"
      :
      :
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
}

static unsigned int sys_kill_task(unsigned int task_id) {
  unsigned int ret;
  __asm__ volatile(
      "mov $11, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(task_id)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_get_initrd_addr(unsigned int module_index) {
  unsigned int ret;
  __asm__ volatile(
      "mov $12, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(module_index)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_exec(const void *elf_addr, const char *name) {
  unsigned int ret;
  __asm__ volatile(
      "mov $13, %%eax\n"
      "mov %1, %%ebx\n"
      "mov %2, %%ecx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(elf_addr), "r"(name)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_wait(unsigned int task_id) {
  unsigned int ret;
  __asm__ volatile(
      "mov $14, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(task_id)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_net_info(net_info_t *info) {
  unsigned int ret;
  __asm__ volatile(
      "mov $18, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(info)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_nic_status(nic_status_t *status) {
  unsigned int ret;
  __asm__ volatile(
      "mov $19, %%eax\n"
      "mov %1, %%ebx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(status)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_net_send(const void *data, uint32_t length) {
  unsigned int ret;
  __asm__ volatile(
      "mov $20, %%eax\n"
      "mov %1, %%ebx\n"
      "mov %2, %%ecx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(data), "r"(length)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_net_recv(void *buf, uint32_t max_len) {
  unsigned int ret;
  __asm__ volatile(
      "mov $21, %%eax\n"
      "mov %1, %%ebx\n"
      "mov %2, %%ecx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(buf), "r"(max_len)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_arp_query(uint32_t ip, uint8_t *mac_out) {
  unsigned int ret;
  __asm__ volatile(
      "mov $22, %%eax\n"
      "mov %1, %%ebx\n"
      "mov %2, %%ecx\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      : "r"(ip), "r"(mac_out)
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

static unsigned int sys_get_ticks(void) {
  unsigned int ret;
  __asm__ volatile(
      "mov $23, %%eax\n"
      "int $0x80\n"
      "mov %%eax, %0\n"
      : "=r"(ret)
      :
      : "eax", "ebx", "ecx", "edx", "memory", "cc");
  return ret;
}

/* EAX=28: sys_open — EBX: filename, EAX: fd (-1 hata) */
static int sys_open_file(const char *filename) {
  int ret;
  __asm__ volatile(
      "int $0x80\n"
      : "=a"(ret)
      : "a"(28), "b"(filename)
      : "memory", "cc");
  return ret;
}

/* EAX=30: sys_close — EBX: fd */
static void sys_close_file(int fd) {
  __asm__ volatile(
      "int $0x80\n"
      :
      : "a"(30), "b"(fd)
      : "memory", "cc");
}

/* EAX=31: sys_readdir — EBX: fd, ECX: index, EDX: shell_dirent_t*
 * Donus: EAX=1 basarili, EAX=0 dizin sonu/hata */
static int sys_readdir_safe(int fd, unsigned int index, shell_dirent_t *entry) {
  int ret;
  __asm__ volatile(
      "int $0x80\n"
      : "=a"(ret)
      : "a"(31), "b"(fd), "c"(index), "d"(entry)
      : "memory", "cc");
  return ret;
}


static void print_hex32(uint32_t value, unsigned int color) {
  char buf[11];
  int i;
  buf[0] = '0'; buf[1] = 'x';
  for (i = 0; i < 8; i++) {
    uint32_t nib = (value >> (28 - i * 4)) & 0x0Fu;
    buf[2 + i] = (char)(nib < 10u ? ('0' + nib) : ('A' + nib - 10u));
  }
  buf[10] = '\0';
  sys_print(buf, color);
}

/* ============================================================ */
/*                  YARDIMCI FONKSIYONLAR                       */
/* ============================================================ */

static int strcmp_local(const char *left, const char *right) {
  while (*left != '\0' && *right != '\0') {
    if (*left != *right)
      return (int)((unsigned char)*left - (unsigned char)*right);
    left++;
    right++;
  }
  return (int)((unsigned char)*left - (unsigned char)*right);
}


static void split_command(char *buffer, char **command, char **arg) {
  char *iter = buffer;

  while (*iter == ' ')
    iter++;

  *command = iter;

  while (*iter != '\0' && *iter != ' ')
    iter++;

  if (*iter == '\0') {
    *arg = iter;
    return;
  }

  *iter = '\0';
  iter++;

  while (*iter == ' ')
    iter++;

  *arg = iter;
}


static unsigned int atoi_local(const char *str, unsigned int *ok) {
  unsigned int value = 0;
  unsigned int saw_digit = 0;

  while (*str == ' ')
    str++;

  if (*str == '+')
    str++;

  while (*str != '\0') {
    if (*str < '0' || *str > '9') {
      *ok = 0;
      return 0;
    }

    saw_digit = 1;
    value = (value * 10u) + (unsigned int)(*str - '0');
    str++;
  }

  *ok = saw_digit;
  return saw_digit ? value : 0u;
}

static unsigned int octal_to_int(const char *str) {
  unsigned int value = 0u;

  while (*str == ' ')
    str++;

  while (*str >= '0' && *str <= '7') {
    value = (value << 3) + (unsigned int)(*str - '0');
    str++;
  }

  return value;
}

static unsigned int round_up_512(unsigned int value) {
  if (value == 0u)
    return 0u;

  return (value + 511u) & ~511u;
}

static int tar_name_equals(const char *tar_name, const char *wanted) {
  unsigned int i;

  for (i = 0u; i < 100u; i++) {
    char left = tar_name[i];
    char right = wanted[i];

    if (left != right)
      return 0;

    if (left == '\0')
      return 1;
  }

  return wanted[100] == '\0';
}

static int tar_find_file(const char *name, const char **out_data,
                         unsigned int *out_size) {
  uint32_t cursor;

  if (fs_start == 0u || !name || name[0] == '\0')
    return 0;

  cursor = fs_start;
  while (1) {
    tar_header_t *header = (tar_header_t *)(uintptr_t)cursor;
    unsigned int size;

    if (header->filename[0] == '\0')
      break;

    size = octal_to_int(header->size);
    if (tar_name_equals(header->filename, name)) {
      if (out_data)
        *out_data = (const char *)(uintptr_t)(cursor + 512u);
      if (out_size)
        *out_size = size;
      return 1;
    }

    cursor += 512u + round_up_512(size);
  }

  return 0;
}

static void print_file_bytes(const char *data, unsigned int size) {
  char out_buf[2];

  out_buf[1] = '\0';
  for (unsigned int i = 0u; i < size; i++) {
    out_buf[0] = data[i];
    sys_print(out_buf, VGA_COLOR_WHITE_ON_BLACK);
  }
}



static void cmd_ls(const char *arg) {
  const char *target = (arg[0] == '\0') ? "/" : arg;
  int fd = sys_open_file(target);

  if (fd < 0) {
    sys_print("Klasor bulunamadi veya acilamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  shell_dirent_t entry;
  unsigned int index = 0;
  while (sys_readdir_safe(fd, index, &entry)) {
    sys_print(entry.name, VGA_COLOR_GREEN_ON_BLACK);
    sys_print("  ", VGA_COLOR_WHITE_ON_BLACK);
    index++;
  }

  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);
  sys_close_file(fd);
}

static void cmd_cat(const char *arg) {
  const char *data;
  unsigned int size;

  if (arg[0] == '\0') {
    sys_print("Kullanim: cat <dosya_adi>\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (fs_start == 0u) {
    sys_print("RAM disk bulunamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (tar_find_file(arg, &data, &size)) {
    print_file_bytes(data, size);
    sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  sys_print("Dosya bulunamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
}

static void cmd_run(const char *arg) {
  const char *elf_addr;
  unsigned int file_size;
  unsigned int task_id;
  char id_buf[12];

  if (arg[0] == '\0') {
    sys_print("Kullanim: run <dosya_adi>\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (!tar_find_file(arg, &elf_addr, &file_size)) {
    sys_print("Dosya bulunamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (file_size < 4u || (unsigned char)elf_addr[0] != 0x7Fu ||
      elf_addr[1] != 'E' || elf_addr[2] != 'L' || elf_addr[3] != 'F') {
    sys_print("Hata: Dosya gecerli bir ELF degil.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  task_id = sys_exec(elf_addr, arg);
  if (task_id == 0u) {
    sys_print("Hata: Program baslatilamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  sys_print("Program gorevi baslatildi. ID=", VGA_COLOR_WHITE_ON_BLACK);
  sys_print(uint_to_dec(task_id, id_buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  if (sys_wait(task_id) != 0u) {
    sys_print("Hata: Program beklenemedi.\n", VGA_COLOR_WHITE_ON_BLACK);
  }
}

/* Isaretssiz tam sayiyi ondalik karakter dizisine donusturur.
   buf en az 12 byte olmali. Donen deger buf pointerinin kendisi. */
static char *uint_to_dec(unsigned int val, char *buf) {
  char tmp[12];
  int i = 0;
  int j;

  if (val == 0u) {
    buf[0] = '0';
    buf[1] = '\0';
    return buf;
  }

  while (val > 0u) {
    tmp[i++] = (char)('0' + (val % 10u));
    val /= 10u;
  }

  /* Tersine cevir */
  for (j = 0; j < i; j++)
    buf[j] = tmp[i - 1 - j];
  buf[i] = '\0';
  return buf;
}

static uint8_t get_rtc_register(uint8_t reg) {
  sys_outb(0x70u, reg);
  return sys_inb(0x71u);
}

static uint8_t bcd_to_decimal(uint8_t bcd) {
  return (uint8_t)((bcd & 0x0Fu) + ((bcd >> 4) * 10u));
}

static void print_two_digits(uint8_t value, unsigned int color) {
  char buf[4];

  if (value < 10u)
    sys_print("0", color);

  sys_print(uint_to_dec((unsigned int)value, buf), color);
}

/* Gorev durumunu kisa metin olarak doner */
static const char *state_str(unsigned int state) {
  switch (state) {
  case TSTATE_RUNNING:  return "RUNNING ";
  case TSTATE_READY:    return "READY   ";
  case TSTATE_SLEEPING: return "SLEEPING";
  case TSTATE_DEAD:     return "DEAD    ";
  case TSTATE_BLOCKED:  return "BLOCKED ";
  default:              return "UNKNOWN ";
  }
}

/* ============================================================ */
/*                  KOMUT ISLEYICILERI                          */
/* ============================================================ */

static void cmd_free(void) {
  mem_info_t info;
  char buf[16];
  unsigned int total_kb;
  unsigned int used_kb;
  unsigned int free_kb;

  sys_get_mem_info(&info);

  total_kb = info.total_pages * 4u;
  used_kb  = info.used_pages  * 4u;
  free_kb  = (info.total_pages > info.used_pages)
             ? (info.total_pages - info.used_pages) * 4u
             : 0u;

  sys_print("Bellek Kullanimi (4KB sayfa x 4 = KB):\n", VGA_COLOR_CYAN_ON_BLACK);
  sys_print("  Toplam : ", VGA_COLOR_WHITE_ON_BLACK);
  sys_print(uint_to_dec(total_kb, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" KB\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("  Kullanilan : ", VGA_COLOR_WHITE_ON_BLACK);
  sys_print(uint_to_dec(used_kb, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" KB\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("  Bos : ", VGA_COLOR_WHITE_ON_BLACK);
  sys_print(uint_to_dec(free_kb, buf), VGA_COLOR_GREEN_ON_BLACK);
  sys_print(" KB\n", VGA_COLOR_WHITE_ON_BLACK);
}

static void cmd_ps(void) {
  task_info_t info;
  unsigned int index;
  char id_buf[8];

  sys_print("ID  DURUM     ISIM\n", VGA_COLOR_CYAN_ON_BLACK);
  sys_print("--  --------  ----------------\n", VGA_COLOR_WHITE_ON_BLACK);

  for (index = 0u; index < 8u; index++) {
    if (sys_get_task_info(index, &info) == 0u)
      break; /* Indeks sinir disi: daha fazla gorev yok */

    if (info.state == TSTATE_DEAD)
      continue; /* Olmus gorevleri gosterme */

    sys_print(uint_to_dec(info.id, id_buf), VGA_COLOR_YELLOW_ON_BLACK);
    sys_print("   ", VGA_COLOR_WHITE_ON_BLACK);
    sys_print(state_str(info.state), VGA_COLOR_WHITE_ON_BLACK);
    sys_print("  ", VGA_COLOR_WHITE_ON_BLACK);
    sys_print(info.name, VGA_COLOR_GREEN_ON_BLACK);
    sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);
  }
}

static void cmd_kill(const char *arg) {
  unsigned int ok;
  unsigned int target_id;
  char id_buf[12];

  target_id = atoi_local(arg, &ok);
  if (!ok || sys_kill_task(target_id) == 0u) {
    sys_print("Hata: Bu gorev sonlandirilamaz.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  sys_print("Gorev [", VGA_COLOR_WHITE_ON_BLACK);
  sys_print(uint_to_dec(target_id, id_buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("] sonlandirildi.\n", VGA_COLOR_WHITE_ON_BLACK);
}

static void cmd_date(void) {
  uint8_t day;
  uint8_t month;
  uint8_t year;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;

  second = bcd_to_decimal(get_rtc_register(0x00u));
  minute = bcd_to_decimal(get_rtc_register(0x02u));
  hour = bcd_to_decimal(get_rtc_register(0x04u));
  day = bcd_to_decimal(get_rtc_register(0x07u));
  month = bcd_to_decimal(get_rtc_register(0x08u));
  year = bcd_to_decimal(get_rtc_register(0x09u));

  sys_print("Tarih: ", VGA_COLOR_WHITE_ON_BLACK);
  print_two_digits(day, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("/", VGA_COLOR_WHITE_ON_BLACK);
  print_two_digits(month, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("/20", VGA_COLOR_WHITE_ON_BLACK);
  print_two_digits(year, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" - Saat: ", VGA_COLOR_WHITE_ON_BLACK);
  print_two_digits(hour, VGA_COLOR_GREEN_ON_BLACK);
  sys_print(":", VGA_COLOR_WHITE_ON_BLACK);
  print_two_digits(minute, VGA_COLOR_GREEN_ON_BLACK);
  sys_print(":", VGA_COLOR_WHITE_ON_BLACK);
  print_two_digits(second, VGA_COLOR_GREEN_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);
}

static void cmd_netinfo(void) {
  net_info_t info;
  char buf[12];

  if (sys_net_info(&info) != 0u) {
    sys_print("Hata: Ag bilgisi alinamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (!info.found) {
    sys_print("Ag karti bulunamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    sys_print("QEMU: -netdev user,id=u1 -device e1000,netdev=u1\n",
              VGA_COLOR_YELLOW_ON_BLACK);
    return;
  }

  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);
  sys_print("  Intel E1000 Ag Karti Bilgisi\n", VGA_COLOR_GREEN_ON_BLACK);
  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);

  sys_print("PCI Konum : Bus:", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(uint_to_dec(info.bus, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" Dev:", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(uint_to_dec(info.slot, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" Fn:", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(uint_to_dec(info.func, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("Vendor ID : ", VGA_COLOR_CYAN_ON_BLACK);
  print_hex32(info.vendor_id, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" (Intel)\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("Device ID : ", VGA_COLOR_CYAN_ON_BLACK);
  print_hex32(info.device_id, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" (82540EM E1000)\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("BAR0 Tipi : ", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(info.bar0_is_mmio ? "Memory Mapped I/O (MMIO)"
                              : "Port I/O",
            VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("BAR0 Adres: ", VGA_COLOR_CYAN_ON_BLACK);
  print_hex32(info.bar0, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("IRQ Line  : ", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(uint_to_dec(info.irq_line, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);
}

static void print_mac(const uint8_t mac[6]) {
  char hex_buf[3];
  int i;
  for (i = 0; i < 6; i++) {
    uint8_t byte = mac[i];
    uint8_t nib_hi = (byte >> 4) & 0x0Fu;
    uint8_t nib_lo = byte & 0x0Fu;
    hex_buf[0] = (char)(nib_hi < 10u ? ('0' + nib_hi) : ('A' + nib_hi - 10u));
    hex_buf[1] = (char)(nib_lo < 10u ? ('0' + nib_lo) : ('A' + nib_lo - 10u));
    hex_buf[2] = '\0';
    sys_print(hex_buf, VGA_COLOR_YELLOW_ON_BLACK);
    if (i < 5)
      sys_print(":", VGA_COLOR_WHITE_ON_BLACK);
  }
}

static void cmd_nic(void) {
  nic_status_t status;
  char buf[12];

  if (sys_nic_status(&status) != 0u) {
    sys_print("Hata: NIC durumu alinamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (!status.initialized) {
    sys_print("E1000 surucusu baslatilmamis.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);
  sys_print("  E1000 NIC Durumu\n", VGA_COLOR_GREEN_ON_BLACK);
  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);

  sys_print("MAC Adresi: ", VGA_COLOR_CYAN_ON_BLACK);
  print_mac(status.mac);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("Link      : ", VGA_COLOR_CYAN_ON_BLACK);
  if (status.link_up) {
    sys_print("UP ", VGA_COLOR_GREEN_ON_BLACK);
    sys_print(uint_to_dec(status.speed, buf), VGA_COLOR_YELLOW_ON_BLACK);
    sys_print(" Mbps\n", VGA_COLOR_GREEN_ON_BLACK);
  } else {
    sys_print("DOWN\n", VGA_COLOR_RED_ON_BLACK);
  }

  sys_print("RX Paket  : ", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(uint_to_dec(status.rx_count, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);
}

static void cmd_netstat(void) {
  nic_status_t status;
  char buf[12];

  if (sys_nic_status(&status) != 0u) {
    sys_print("Hata: NIC durumu alinamadi.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  if (!status.initialized) {
    sys_print("E1000 surucusu baslatilmamis.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);
  sys_print("  E1000 Ag Istatistikleri (NETSTAT)\n", VGA_COLOR_GREEN_ON_BLACK);
  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);

  sys_print("Alinan Paket: ", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(uint_to_dec(status.rx_count, buf), VGA_COLOR_YELLOW_ON_BLACK);
  sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

  if (status.rx_count > 0) {
    sys_print("\n[Son Paket Bilgisi]\n", VGA_COLOR_CYAN_ON_BLACK);
    
    sys_print("Tip       : 0x", VGA_COLOR_WHITE_ON_BLACK);
    print_hex32((uint32_t)status.last_eth_type, VGA_COLOR_YELLOW_ON_BLACK);
    sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

    sys_print("Kaynak MAC: ", VGA_COLOR_WHITE_ON_BLACK);
    print_mac(status.last_src_mac);
    sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);
  } else {
    sys_print("\nHenuz paket alinmadi.\n", VGA_COLOR_WHITE_ON_BLACK);
  }

  sys_print("========================================\n",
            VGA_COLOR_GREEN_ON_BLACK);
}

static void cmd_ping_gw(void) {
  nic_status_t status;
  arp_packet_raw_t arp;
  int i;

  if (sys_nic_status(&status) != 0u || !status.initialized) {
    sys_print("Hata: NIC hazir degil.\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  /* Ethernet Header (Dest: Broadcast, Src: Bizim MAC, Type: ARP) */
  for (i = 0; i < 6; i++) {
    arp.dest_mac[i] = 0xFF;
    arp.src_mac[i]  = status.mac[i];
  }
  arp.eth_type = htons(0x0806);

  /* ARP Payload */
  arp.htype = htons(1);      /* Ethernet */
  arp.ptype = htons(0x0800); /* IPv4 */
  arp.hlen  = 6;             /* MAC length */
  arp.plen  = 4;             /* IP length */
  arp.opcode = htons(1);     /* ARP Request */

  for (i = 0; i < 6; i++) {
    arp.sender_mac[i] = status.mac[i];
    arp.target_mac[i] = 0x00;
  }

  /* Kendi IP'miz (QEMU'da genelde 10.0.2.15) */
  arp.sender_ip[0] = 10;
  arp.sender_ip[1] = 0;
  arp.sender_ip[2] = 2;
  arp.sender_ip[3] = 15;

  /* Gateway IP'si (QEMU'da genelde 10.0.2.2) */
  arp.target_ip[0] = 10;
  arp.target_ip[1] = 0;
  arp.target_ip[2] = 2;
  arp.target_ip[3] = 2;

  sys_print("Gateway'e (10.0.2.2) ARP Request gonderiliyor...\n", VGA_COLOR_CYAN_ON_BLACK);
  
  sys_net_send(&arp, sizeof(arp_packet_raw_t));
  
  sys_print("Paket gonderildi.\n", VGA_COLOR_GREEN_ON_BLACK);
}

/* ============================================================ */
/*              IPv4 + ICMP PING IMPLEMENTASYONU                 */
/* ============================================================ */

typedef struct {
  uint8_t  ver_ihl;       /* Version (4) + IHL (5) = 0x45       */
  uint8_t  tos;           /* Type of Service                    */
  uint16_t total_len;     /* Total Length (big endian)           */
  uint16_t id;            /* Identification                     */
  uint16_t flags_frag;    /* Flags + Fragment Offset             */
  uint8_t  ttl;           /* Time to Live                       */
  uint8_t  protocol;      /* Protocol (1=ICMP)                  */
  uint16_t checksum;      /* Header Checksum                    */
  uint8_t  src_ip[4];     /* Source IP                          */
  uint8_t  dst_ip[4];     /* Destination IP                     */
} __attribute__((packed)) ipv4_header_t;

typedef struct {
  uint8_t  type;          /* 8=Echo Request, 0=Echo Reply       */
  uint8_t  code;
  uint16_t checksum;
  uint16_t id;
  uint16_t sequence;
} __attribute__((packed)) icmp_header_t;

typedef struct {
  uint16_t src_port;
  uint16_t dst_port;
  uint16_t length;
  uint16_t checksum;
} __attribute__((packed)) udp_header_t;

typedef struct {
  uint16_t id;
  uint16_t flags;
  uint16_t qdcount;
  uint16_t ancount;
  uint16_t nscount;
  uint16_t arcount;
} __attribute__((packed)) dns_header_t;

/* Ethernet(14) + IPv4(20) + ICMP(8) + Payload(32) = 74 byte */
typedef struct {
  uint8_t       dest_mac[6];
  uint8_t       src_mac[6];
  uint16_t      eth_type;     /* 0x0800 = IPv4 */
  ipv4_header_t ip;
  icmp_header_t icmp;
  uint8_t       payload[32];
} __attribute__((packed)) ping_packet_t;

static uint16_t ip_checksum(const void *data, unsigned int len) {
  const uint8_t *ptr = (const uint8_t *)data;
  uint32_t sum = 0;
  unsigned int i;

  for (i = 0; i + 1 < len; i += 2) {
    sum += (uint32_t)((uint16_t)ptr[i] << 8 | ptr[i + 1]);
  }
  if (len & 1) {
    sum += (uint32_t)ptr[len - 1] << 8;
  }

  while (sum >> 16)
    sum = (sum & 0xFFFFu) + (sum >> 16);

  return htons((uint16_t)(~sum & 0xFFFFu));
}

static uint32_t parse_ip(const char *str) {
  uint32_t octets[4];
  unsigned int octet_idx = 0;
  unsigned int val = 0;
  unsigned int i = 0;

  octets[0] = 0; octets[1] = 0; octets[2] = 0; octets[3] = 0;

  while (str[i] != '\0' && octet_idx < 4) {
    if (str[i] >= '0' && str[i] <= '9') {
      val = val * 10 + (unsigned int)(str[i] - '0');
    } else if (str[i] == '.') {
      if (val > 255) return 0;
      octets[octet_idx++] = val;
      val = 0;
    } else {
      return 0;
    }
    i++;
  }

  if (octet_idx != 3 || val > 255) return 0;
  octets[3] = val;

  /* Little-endian uint32_t: octets[0] in lowest byte */
  return (uint32_t)octets[0] | ((uint32_t)octets[1] << 8) |
         ((uint32_t)octets[2] << 16) | ((uint32_t)octets[3] << 24);
}

static void print_ip(uint32_t ip, unsigned int color) {
  char buf[12];
  sys_print(uint_to_dec((ip >> 0) & 0xFF, buf), color);
  sys_print(".", color);
  sys_print(uint_to_dec((ip >> 8) & 0xFF, buf), color);
  sys_print(".", color);
  sys_print(uint_to_dec((ip >> 16) & 0xFF, buf), color);
  sys_print(".", color);
  sys_print(uint_to_dec((ip >> 24) & 0xFF, buf), color);
}

static int arp_resolve(uint32_t target_ip, uint8_t *mac_out) {
  nic_status_t nic;
  arp_packet_raw_t arp;
  unsigned int attempt;
  unsigned int wait;
  int i;

  /* Once cache'e bak */
  if (sys_arp_query(target_ip, mac_out))
    return 1;

  /* NIC bilgisini al */
  if (sys_nic_status(&nic) != 0u || !nic.initialized)
    return 0;

  for (attempt = 0; attempt < 3; attempt++) {
    /* ARP Request gonder */
    for (i = 0; i < 6; i++) {
      arp.dest_mac[i] = 0xFF;
      arp.src_mac[i]  = nic.mac[i];
      arp.sender_mac[i] = nic.mac[i];
      arp.target_mac[i] = 0x00;
    }
    arp.eth_type = htons(0x0806);
    arp.htype = htons(1);
    arp.ptype = htons(0x0800);
    arp.hlen  = 6;
    arp.plen  = 4;
    arp.opcode = htons(1);

    arp.sender_ip[0] = 10; arp.sender_ip[1] = 0;
    arp.sender_ip[2] = 2;  arp.sender_ip[3] = 15;

    arp.target_ip[0] = (uint8_t)(target_ip & 0xFF);
    arp.target_ip[1] = (uint8_t)((target_ip >> 8) & 0xFF);
    arp.target_ip[2] = (uint8_t)((target_ip >> 16) & 0xFF);
    arp.target_ip[3] = (uint8_t)((target_ip >> 24) & 0xFF);

    sys_net_send(&arp, sizeof(arp_packet_raw_t));

    /* 500ms bekle (50 tick @ 100Hz) */
    for (wait = 0; wait < 500; wait++) {
      /* RX kuyruğunu bos at (ARP reply kernel tarafindan otomatik islenir) */
      uint8_t tmp[64];
      sys_net_recv(tmp, sizeof(tmp));

      if (sys_arp_query(target_ip, mac_out))
        return 1;

      /* Kisa bekleme */
      {
        volatile unsigned int d;
        for (d = 0; d < 10000; d++) { __asm__ volatile("nop"); }
      }
    }
  }

  return 0; /* 3 deneme sonra basarisiz */
}

/* Alan adini DNS formatina cevirir (orn: www.google.com -> 3www6google3com0) */
static unsigned int build_dns_query_name(uint8_t *qname, const char *host) {
  unsigned int i = 0;
  while (*host) {
    unsigned int count_pos = i++;
    unsigned int count = 0;
    while (*host && *host != '.') {
      qname[i++] = *host++;
      count++;
    }
    qname[count_pos] = (uint8_t)count;
    if (*host == '.') host++;
  }
  qname[i++] = 0;
  return i;
}

static int dns_resolve(const char *domain, uint32_t *ip_out) {
  uint32_t dns_ip;
  uint8_t gw_mac[6];
  nic_status_t nic;
  unsigned int attempt;
  unsigned int wait;
  int i;
  static uint16_t dns_tx_id = 0x1234;
  
  /* Ethernet + IPv4 + UDP + DNS Header + Query Name + QTYPE(2) + QCLASS(2) */
  uint8_t tx_buf[1024];
  uint8_t rx_buf[1024];
  
  sys_nic_status(&nic);
  dns_ip = parse_ip("10.0.2.3"); /* QEMU dahili DNS sunucusu */
  
  sys_print("DNS cozumleniyor: ", VGA_COLOR_CYAN_ON_BLACK);
  sys_print(domain, VGA_COLOR_WHITE_ON_BLACK);
  sys_print("...", VGA_COLOR_CYAN_ON_BLACK);
  
  if (!arp_resolve(parse_ip("10.0.2.2"), gw_mac)) {
    sys_print(" ARP Basarisiz\n", VGA_COLOR_RED_ON_BLACK);
    return 0;
  }
  
  for (attempt = 0; attempt < 3; attempt++) {
    unsigned int qname_len;
    unsigned int udp_payload_len;
    unsigned int total_len;
    ipv4_header_t *ip;
    udp_header_t *udp;
    dns_header_t *dns;
    uint8_t *qname;
    
    /* Headers setup */
    for (i = 0; i < 6; i++) {
      tx_buf[i] = gw_mac[i];
      tx_buf[i+6] = nic.mac[i];
    }
    tx_buf[12] = 0x08; tx_buf[13] = 0x00; /* IPv4 */
    
    ip = (ipv4_header_t *)(tx_buf + 14);
    ip->ver_ihl = 0x45;
    ip->tos = 0;
    ip->id = htons((uint16_t)(0x1000 + attempt));
    ip->flags_frag = 0;
    ip->ttl = 64;
    ip->protocol = 17; /* UDP */
    ip->checksum = 0;
    ip->src_ip[0] = 10; ip->src_ip[1] = 0; ip->src_ip[2] = 2; ip->src_ip[3] = 15;
    ip->dst_ip[0] = (uint8_t)(dns_ip & 0xFF);
    ip->dst_ip[1] = (uint8_t)((dns_ip >> 8) & 0xFF);
    ip->dst_ip[2] = (uint8_t)((dns_ip >> 16) & 0xFF);
    ip->dst_ip[3] = (uint8_t)((dns_ip >> 24) & 0xFF);
    
    udp = (udp_header_t *)(tx_buf + 34);
    udp->src_port = htons(12345);
    udp->dst_port = htons(53);
    udp->checksum = 0;
    
    dns = (dns_header_t *)(tx_buf + 42);
    dns->id = htons(dns_tx_id);
    dns->flags = htons(0x0100); /* Standard query, recursion desired */
    dns->qdcount = htons(1);
    dns->ancount = 0;
    dns->nscount = 0;
    dns->arcount = 0;
    
    qname = tx_buf + 54;
    qname_len = build_dns_query_name(qname, domain);
    
    /* QTYPE = A (1), QCLASS = IN (1) */
    qname[qname_len++] = 0x00; qname[qname_len++] = 0x01;
    qname[qname_len++] = 0x00; qname[qname_len++] = 0x01;
    
    udp_payload_len = sizeof(dns_header_t) + qname_len;
    udp->length = htons((uint16_t)(sizeof(udp_header_t) + udp_payload_len));
    
    total_len = 20 + sizeof(udp_header_t) + udp_payload_len;
    ip->total_len = htons((uint16_t)total_len);
    ip->checksum = ip_checksum(ip, 20);
    
    /* Flush RX */
    while (sys_net_recv(rx_buf, sizeof(rx_buf)) > 0) {}
    
    sys_net_send(tx_buf, 14 + total_len);
    
    /* Wait for response (500ms limit) */
    for (wait = 0; wait < 1000; wait++) {
      unsigned int rx_len = sys_net_recv(rx_buf, sizeof(rx_buf));
      if (rx_len >= 54) {
        uint16_t eth_type = (uint16_t)((uint16_t)rx_buf[12] << 8 | rx_buf[13]);
        if (eth_type == 0x0800u) {
          ipv4_header_t *rx_ip = (ipv4_header_t *)(rx_buf + 14);
          if (rx_ip->protocol == 17) { /* UDP */
            udp_header_t *rx_udp = (udp_header_t *)(rx_buf + 14 + (rx_ip->ver_ihl & 0x0F) * 4);
            if (ntohs(rx_udp->src_port) == 53 && ntohs(rx_udp->dst_port) == 12345) {
              dns_header_t *rx_dns = (dns_header_t *)((uint8_t *)rx_udp + 8);
              if (rx_dns->id == htons(dns_tx_id) && (ntohs(rx_dns->flags) & 0x8000)) {
                /* Valid DNS Response */
                if (ntohs(rx_dns->ancount) > 0) {
                  /* Skip header + query to find answer */
                  uint8_t *ptr = (uint8_t *)rx_dns + 12;
                  int q;
                  for (q = 0; q < ntohs(rx_dns->qdcount); q++) {
                    while (*ptr != 0 && (*ptr & 0xC0) != 0xC0 && ptr < (rx_buf + rx_len)) ptr++;
                    if ((*ptr & 0xC0) == 0xC0) ptr += 2; /* Pointer */
                    else ptr++; /* Null byte */
                    ptr += 4; /* QTYPE + QCLASS */
                  }
                  
                  /* Arama loop u ile donen kayitlardan tip A (1) olani bulalim */
                  int a;
                  for (a = 0; a < ntohs(rx_dns->ancount); a++) {
                    if (ptr >= rx_buf + rx_len) break;
                    
                    /* Read name */
                    if ((*ptr & 0xC0) == 0xC0) ptr += 2; /* Pointer */
                    else { while (*ptr != 0 && ptr < rx_buf + rx_len) ptr++; ptr++; } /* Name */
                    
                    uint16_t atype = (uint16_t)((uint16_t)ptr[0] << 8 | ptr[1]);
                    ptr += 8; /* Type, Class, TTL */
                    uint16_t rdlen = (uint16_t)((uint16_t)ptr[0] << 8 | ptr[1]);
                    ptr += 2;
                    
                    if (atype == 1 && rdlen == 4) { /* Type A (IPv4) */
                      *ip_out = (uint32_t)ptr[0] | ((uint32_t)ptr[1] << 8) | ((uint32_t)ptr[2] << 16) | ((uint32_t)ptr[3] << 24);
                      sys_print(" OK (", VGA_COLOR_GREEN_ON_BLACK);
                      print_ip(*ip_out, VGA_COLOR_WHITE_ON_BLACK);
                      sys_print(")\n", VGA_COLOR_GREEN_ON_BLACK);
                      dns_tx_id++;
                      return 1;
                    } else {
                      ptr += rdlen; /* Atla */
                    }
                  }
                }
                sys_print(" IP bulunamadi (A kaydi yok)\n", VGA_COLOR_RED_ON_BLACK);
                return 0; /* Answered but no A record */
              } else {
                sys_print(" [DNS ID uyusmuyor veya response degil]\n", VGA_COLOR_YELLOW_ON_BLACK);
              }
            }
          }
        }
      }
      volatile unsigned int d;
      for (d = 0; d < 5000; d++) { __asm__ volatile("nop"); }
    }
    dns_tx_id++;
  }
  
  sys_print(" Zaman asimi\n", VGA_COLOR_RED_ON_BLACK);
  return 0;
}

static void cmd_ping(const char *arg) {
  uint32_t target_ip;
  uint32_t gw_ip;
  uint8_t gw_mac[6];
  nic_status_t nic;
  ping_packet_t pkt;
  uint8_t rx_buf[128];
  unsigned int rx_len;
  unsigned int t_start, t_end;
  unsigned int wait;
  unsigned int seq;
  char buf[12];
  int i;
  static uint16_t ping_id = 0x4755; /* 'GU' */

  if (arg[0] == '\0') {
    sys_print("Kullanim: ping <ip_adresi>\n", VGA_COLOR_WHITE_ON_BLACK);
    sys_print("Ornek  : ping 8.8.8.8\n", VGA_COLOR_WHITE_ON_BLACK);
    return;
  }

  /* IP adresi parse, basarisiz olursa DNS dene */
  target_ip = parse_ip(arg);
  if (target_ip == 0) {
    if (!dns_resolve(arg, &target_ip)) {
      return;
    }
  }

  /* NIC kontrolu */
  if (sys_nic_status(&nic) != 0u || !nic.initialized) {
    sys_print("Hata: NIC hazir degil.\n", VGA_COLOR_RED_ON_BLACK);
    return;
  }

  /* Gateway ARP cozumle */
  gw_ip = parse_ip("10.0.2.2");
  sys_print("Gateway (10.0.2.2) ARP cozumleniyor...", VGA_COLOR_CYAN_ON_BLACK);

  if (!arp_resolve(gw_ip, gw_mac)) {
    sys_print(" BASARISIZ\n", VGA_COLOR_RED_ON_BLACK);
    sys_print("Hata: Gateway MAC adresi alinamadi.\n", VGA_COLOR_RED_ON_BLACK);
    return;
  }
  sys_print(" OK\n", VGA_COLOR_GREEN_ON_BLACK);

  /* 4 ping gonder */
  sys_print("PING ", VGA_COLOR_CYAN_ON_BLACK);
  print_ip(target_ip, VGA_COLOR_YELLOW_ON_BLACK);
  sys_print(" - 4 paket gonderiliyor\n", VGA_COLOR_CYAN_ON_BLACK);

  for (seq = 1; seq <= 4; seq++) {
    /* --- Paketi olustur --- */
    /* Ethernet */
    for (i = 0; i < 6; i++) {
      pkt.dest_mac[i] = gw_mac[i];
      pkt.src_mac[i]  = nic.mac[i];
    }
    pkt.eth_type = htons(0x0800);

    /* IPv4 */
    pkt.ip.ver_ihl   = 0x45;
    pkt.ip.tos       = 0;
    pkt.ip.total_len = htons(20 + 8 + 32); /* IP(20) + ICMP(8) + Data(32) */
    pkt.ip.id        = htons((uint16_t)(ping_id + seq));
    pkt.ip.flags_frag = 0;
    pkt.ip.ttl       = 64;
    pkt.ip.protocol  = 1; /* ICMP */
    pkt.ip.checksum  = 0;
    pkt.ip.src_ip[0] = 10; pkt.ip.src_ip[1] = 0;
    pkt.ip.src_ip[2] = 2;  pkt.ip.src_ip[3] = 15;
    pkt.ip.dst_ip[0] = (uint8_t)(target_ip & 0xFF);
    pkt.ip.dst_ip[1] = (uint8_t)((target_ip >> 8) & 0xFF);
    pkt.ip.dst_ip[2] = (uint8_t)((target_ip >> 16) & 0xFF);
    pkt.ip.dst_ip[3] = (uint8_t)((target_ip >> 24) & 0xFF);
    pkt.ip.checksum  = ip_checksum(&pkt.ip, 20);

    /* ICMP Echo Request */
    pkt.icmp.type     = 8; /* Echo Request */
    pkt.icmp.code     = 0;
    pkt.icmp.checksum = 0;
    pkt.icmp.id       = htons(ping_id);
    pkt.icmp.sequence = htons((uint16_t)seq);

    /* Payload: 'A' * 32 */
    for (i = 0; i < 32; i++) pkt.payload[i] = (uint8_t)('A' + (i % 26));

    /* ICMP checksum (ICMP header + payload) */
    pkt.icmp.checksum = ip_checksum(&pkt.icmp, 8 + 32);

    /* --- Gonder --- */
    /* Onceki paketleri bosalt */
    while (sys_net_recv(rx_buf, sizeof(rx_buf)) > 0) {}

    t_start = sys_get_ticks();
    sys_net_send(&pkt, sizeof(ping_packet_t));

    /* --- Yanit bekle (3 saniye timeout) --- */
    for (wait = 0; wait < 30000; wait++) {
      rx_len = sys_net_recv(rx_buf, sizeof(rx_buf));
      if (rx_len >= 34) { /* Eth(14) + IP(20) = minimum */
        uint16_t eth_type_rx = (uint16_t)((uint16_t)rx_buf[12] << 8 | rx_buf[13]);

        if (eth_type_rx == 0x0800u) { /* IPv4 */
          ipv4_header_t *ip_rx = (ipv4_header_t *)(rx_buf + 14);

          if (ip_rx->protocol == 1 && rx_len >= 42) { /* ICMP */
            icmp_header_t *icmp_rx = (icmp_header_t *)(rx_buf + 34);

            if (icmp_rx->type == 0 && /* Echo Reply */
                icmp_rx->id == htons(ping_id) &&
                icmp_rx->sequence == htons((uint16_t)seq)) {
              t_end = sys_get_ticks();

              sys_print("  Yanit: ", VGA_COLOR_WHITE_ON_BLACK);
              print_ip(target_ip, VGA_COLOR_GREEN_ON_BLACK);
              sys_print(" icmp_seq=", VGA_COLOR_WHITE_ON_BLACK);
              sys_print(uint_to_dec(seq, buf), VGA_COLOR_YELLOW_ON_BLACK);
              sys_print(" ttl=", VGA_COLOR_WHITE_ON_BLACK);
              sys_print(uint_to_dec((unsigned int)ip_rx->ttl, buf), VGA_COLOR_YELLOW_ON_BLACK);
              sys_print(" sure=", VGA_COLOR_WHITE_ON_BLACK);
              sys_print(uint_to_dec((t_end - t_start), buf), VGA_COLOR_GREEN_ON_BLACK);
              sys_print("ms\n", VGA_COLOR_GREEN_ON_BLACK);
              goto next_ping;
            }
          }
        }
      }

      /* Kisa bekleme */
      {
        volatile unsigned int d;
        for (d = 0; d < 5000; d++) { __asm__ volatile("nop"); }
      }
    }

    /* Timeout */
    sys_print("  Zaman asimi: icmp_seq=", VGA_COLOR_RED_ON_BLACK);
    sys_print(uint_to_dec(seq, buf), VGA_COLOR_YELLOW_ON_BLACK);
    sys_print("\n", VGA_COLOR_RED_ON_BLACK);

next_ping:
    /* Paketler arasi 1 saniye bekle (sonuncuda bekleme) */
    if (seq < 4) {
      unsigned int delay_start = sys_get_ticks();
      while ((sys_get_ticks() - delay_start) < 1000) {
        /* RX kuyrugunu bosalt */
        sys_net_recv(rx_buf, sizeof(rx_buf));
        __asm__ volatile("nop");
      }
    }
  }

  sys_print("Ping tamamlandi.\n", VGA_COLOR_CYAN_ON_BLACK);
}

/* ============================================================ */
/*                  GIRIS NOKTASI                               */
/* ============================================================ */

void _start(void) {
  message_t msg;
  char cmd_buffer[128];
  char *command;
  char *arg;
  char out_buf[2];
  unsigned int cmd_len = 0;
  unsigned int raw_scancode;

  fs_start = sys_get_initrd_addr(0u);
  out_buf[1] = '\0';
  sys_print("\n--- Gummy OS Shell ---\n", VGA_COLOR_WHITE_ON_BLACK);
  print_prompt();

  while (1) {
    if (sys_recv(&msg) != 0)
      continue;

    if (msg.type != MSG_KEYPRESS)
      continue;

    raw_scancode = msg.data2 & 0x7Fu;

    /* ----- ENTER ----- */
    if ((char)msg.data1 == '\n') {
      if (raw_scancode != 0x1Cu)
        continue;

      cmd_buffer[cmd_len] = '\0';
      sys_print("\n", VGA_COLOR_WHITE_ON_BLACK);

      split_command(cmd_buffer, &command, &arg);

      if (command[0] == '\0') {
      } else if (strcmp_local(command, "help") == 0) {
        sys_print("Komutlar: help, ping, free, ps, date, clear, kill <id>, ls, cat <dosya>, run <elf>, netinfo, nic, netstat, ping_gw, ping <ip>\n", VGA_COLOR_WHITE_ON_BLACK);
      } else if (strcmp_local(command, "ping") == 0) {
        if (arg[0] != '\0') {
          cmd_ping(arg);
        } else {
          sys_print("pong!\n", VGA_COLOR_WHITE_ON_BLACK);
        }
      } else if (strcmp_local(command, "free") == 0) {
        cmd_free();
      } else if (strcmp_local(command, "ps") == 0) {
        cmd_ps();
      } else if (strcmp_local(command, "date") == 0) {
        cmd_date();
      } else if (strcmp_local(command, "clear") == 0) {
        sys_clear_screen();
      } else if (strcmp_local(command, "kill") == 0) {
        cmd_kill(arg);
      } else if (strcmp_local(command, "ls") == 0) {
        cmd_ls(arg);
      } else if (strcmp_local(command, "cat") == 0) {
        cmd_cat(arg);
      } else if (strcmp_local(command, "run") == 0) {
        cmd_run(arg);
      } else if (strcmp_local(command, "netinfo") == 0) {
        cmd_netinfo();
      } else if (strcmp_local(command, "nic") == 0) {
        cmd_nic();
      } else if (strcmp_local(command, "netstat") == 0) {
        cmd_netstat();
      } else if (strcmp_local(command, "ping_gw") == 0) {
        cmd_ping_gw();
      } else if (cmd_len != 0) {
        sys_print("Bilinmeyen komut.\n", VGA_COLOR_WHITE_ON_BLACK);
      }

      cmd_len = 0;
      print_prompt();
      continue;
    }

    /* ----- BACKSPACE ----- */
    if ((char)msg.data1 == '\b') {
      if (raw_scancode != 0x0Eu)
        continue;

      if (cmd_len > 0) {
        cmd_len--;
        sys_print("\b", VGA_COLOR_WHITE_ON_BLACK);
      }
      continue;
    }

    /* ----- Normal karakter ----- */
    if (msg.data1 < 32u || msg.data1 > 126u)
      continue;

    if (cmd_len < 127u) {
      cmd_buffer[cmd_len] = (char)msg.data1;
      cmd_len++;
      out_buf[0] = (char)msg.data1;
      sys_print(out_buf, VGA_COLOR_WHITE_ON_BLACK);
    }
  }
}
