/*
 * Gummy OS - Görev Yönetimi (Task/Process) Başlık Dosyası
 *
 * Her görev (task), kendine ait bir yürütme bağlamını (context) tutar.
 * Context switch sırasında bu bağlam kaydedilip yüklenir.
 *
 * Şu an için: Kernel (Task 0) ve ELF modulu icin mantiksal task kaydi
 * (Task 1) mevcuttur. Tam context-switch altyapisi ileride genisletilecektir.
 */

#ifndef TASK_H
#define TASK_H

#include "gdt_idt.h"
#include "ipc.h"
#include "vfs.h"
#include <stdint.h>

#define TASK_MAX_COUNT 8u
#define TASK_MSG_QUEUE_CAPACITY 256u
#define TASK_USER_STACK_TOP 0x00116000u


/* ============================================================ */
/*                  GÖREV DURUMU                                */
/* ============================================================ */

typedef enum {
  TASK_RUNNING = 0,  /* Şu an çalışan görev (sadece 1 adet)         */
  TASK_READY = 1,    /* Çalışmaya hazır, zamanlayıcı onu seçecek     */
  TASK_SLEEPING = 2, /* Uyku modunda, belirli tik sonra devam edecek */
  TASK_DEAD = 3,     /* Sonlandırılmış, cleanup bekliyor             */
  TASK_BLOCKED = 4,  /* IPC mesajı beklerken bloklanmış (sys_recv)   */
  TASK_FREE = 5      /* Slot boş ve tekrar kullanılabilir            */
} task_state_t;

/* ============================================================ */
/*                  BEKLEME KUYRUKLARI                          */
/* ============================================================ */

struct task;

typedef struct wait_queue_node {
  struct task *task;
  struct wait_queue_node *next;
} wait_queue_node_t;

typedef struct wait_queue {
  wait_queue_node_t *head;
  wait_queue_node_t *tail;
} wait_queue_t;

void wait_queue_init(wait_queue_t *wq);
void task_sleep_on(wait_queue_t *wq, isr_regs_t *regs);
void task_wake_up(wait_queue_t *wq);

/* ============================================================ */
/*                  GÖREV KONTROL BLOĞU (TCB)                  */
/* ============================================================ */

/*
 * task_t - Task Control Block (Görev Kontrol Bloğu)
 *
 * Her görev bir task_t yapısına sahiptir.
 * Görevler, döngüsel bağlı liste (circular linked list) olarak tutulur.
 *
 * Kayıtlı CPU durumu:
 *   esp: Görevin kernel yığın işaretçisi. Context switch sırasında
 *        bu değer kullanılarak tüm diğer kayıtlara ulaşılır.
 *   Diğer kayıtlar kernel yığınında depolıdır (pusha aracılığıyla).
 */
typedef struct task {
  /* ---- Kimlik ---- */
  uint32_t id;        /* Benzersiz görev kimliği                  */
  char name[16];      /* Görev adı (null-terminated, 15 kar + \0) */
  task_state_t state; /* Görevin mevcut durumu                    */

  /* ---- CPU Bağlamı ---- */
  uint32_t esp;    /* Kernel yığın işaretçisi (context switch) */
  uint32_t eip;    /* Sonraki çalıştırılacak komut adresi      */
  uint32_t eflags; /* CPU bayrak yazmacı                       */
  isr_regs_t saved_regs; /* Son kaydedilen tam kesme/syscall bağlamı */

  /* ---- Bellek ---- */
  uint32_t *page_dir; /* Bu görevin sayfa dizini (CR3)            */

  /* ---- Zamanlama ---- */
  uint32_t ticks;       /* Bu time slice'ta kullanılan tik sayısı   */
  uint32_t time_slice;  /* Her görevin kaç tik çalışacağı           */
  uint32_t total_ticks; /* Görevin toplam çalışma tiki              */

  /* ---- IPC Posta Kutusu ---- */
  message_t msg_queue[TASK_MSG_QUEUE_CAPACITY];
  uint32_t msg_head;
  uint32_t msg_tail;
  uint32_t msg_count;
  wait_queue_t ipc_wait_queue;
  wait_queue_t wait_queue;

  /* ---- Dosya Tanımlayıcıları (FD) ---- */
  vfs_node_t *fd_table[16];

  /* ---- Döngüsel Bağlı Liste ---- */
  struct task *next; /* Bir sonraki görev (son → ilk'e döner)    */
} task_t;

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/*
 * task_init - Kernel Task (Task 0) oluşturur.
 * Mevcut kernel akışını bir görev olarak tanımlar.
 */
void task_init(void);

/*
 * scheduler - Timer interrupt'ında çağrılır.
 * Round-robin ile bir sonraki göreve geçer.
 * regs: Timer interrupt anında kaydedilen CPU durumu
 */
void scheduler(isr_regs_t *regs);

/* Zaman dilimini beklemeden gorevi hemen aktif hale getirir. */
void scheduler_preempt(task_t *preferred, isr_regs_t *regs);

/* Yeni Ring 3 gorev kaydi olusturur. */
int task_create_user(uint32_t id, const char *name, uint32_t entry_point,
                     uint32_t user_stack_top, uint32_t *page_dir);

/* Verilen task'in kaydedilmis baglamina gecer. */
void task_switch_context(task_t *next, isr_regs_t *regs);

/* Verilen gorevin mevcut kesme/syscall baglamini kaydeder. */
void task_capture_context(task_t *task, const isr_regs_t *regs);

/* Su anki gorevden sonra calisabilecek sonraki kullanici gorevini bulur. */
task_t *task_get_next_ready_user(void);

/*
 * task_get_current - Şu an çalışan görevi döndür.
 */
task_t *task_get_current(void);

/*
 * task_get_count - Toplam görev sayısı.
 */
uint32_t task_get_count(void);

/* Task ID ile gorev bulur (bulunamazsa NULL). */
task_t *task_get_by_id(uint32_t id);

/* Gorev tablosundaki indeks ile gorev bulur (sinir disi ise NULL). */
task_t *task_get_by_index(uint32_t index);

/* Mantiksal olarak calisan gorevi degistirir. */
void task_set_current(task_t *task);

/* Gorevi TASK_DEAD olarak isaretler (kernel gorevi haric). */
int task_kill(uint32_t id);

/* DEAD gorevin bellegini serbest birakir ve slotu TASK_FREE yapar. */
void task_cleanup(uint32_t task_id);

/* Hedef gorevin mailbox'una mesaj birakir. */
int task_mailbox_send(uint32_t target_id, const message_t *msg);

/* Verilen gorevin mailbox'undan mesaj ceker (varsa). */
int task_mailbox_receive(uint32_t task_id, message_t *out_msg);

/* Mailbox doluluk kontrolu. */
int task_mailbox_has_message(uint32_t task_id);

#endif /* TASK_H */
