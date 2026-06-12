/*
 * Gummy OS - Görev Yönetimi (Task Management)
 *
 * Şu an: Kernel Task (Task 0) ve IPC icin modul task kaydi (Task 1) mevcuttur.
 * Scheduler, timer interrupt'ında çağrılır.
 * İleride: task_create() ile yeni görevler eklenecek.
 */

#include "task.h"
#include "paging.h"
#include "vga.h"

/* Standart C kutuphanesi kullanilmaz: basit string kopyalama yardimcisi */
static void k_strncpy(char *dst, const char *src, uint32_t n) {
  uint32_t i;
  for (i = 0; i < n - 1u && src[i] != '\0'; i++)
    dst[i] = src[i];
  dst[i] = '\0';
}

/* ============================================================ */
/*                  GLOBAL GÖREV LISTESI                        */
/* ============================================================ */

/*
 * kernel_task: Task 0 — mevcut kernel akışı.
 * Statik olarak tanımlı, dinamik tahsis gerekmez.
 */
static task_t task_table[TASK_MAX_COUNT];

/* Şu an çalışan görev */
static task_t *current_task = (task_t *)0;

/* Toplam görev sayısı */
static uint32_t task_count = 0;

static void task_reset_queue(task_t *task);
static int task_id_is_active(uint32_t id);

#define WAIT_QUEUE_NODE_POOL_SIZE 1024u

static wait_queue_node_t wait_queue_node_pool[WAIT_QUEUE_NODE_POOL_SIZE];
static wait_queue_node_t *wait_queue_free_list = (wait_queue_node_t *)0;

static void wait_queue_pool_init(void) {
  uint32_t i;

  for (i = 0; i < WAIT_QUEUE_NODE_POOL_SIZE - 1u; i++) {
    wait_queue_node_pool[i].task = (task_t *)0;
    wait_queue_node_pool[i].next = &wait_queue_node_pool[i + 1u];
  }

  wait_queue_node_pool[WAIT_QUEUE_NODE_POOL_SIZE - 1u].task = (task_t *)0;
  wait_queue_node_pool[WAIT_QUEUE_NODE_POOL_SIZE - 1u].next = (wait_queue_node_t *)0;
  wait_queue_free_list = &wait_queue_node_pool[0];
}

static wait_queue_node_t *wait_queue_node_alloc(void) {
  wait_queue_node_t *node = wait_queue_free_list;

  if (!node)
    return (wait_queue_node_t *)0;

  wait_queue_free_list = node->next;
  node->next = (wait_queue_node_t *)0;
  node->task = (task_t *)0;
  return node;
}

static void wait_queue_node_free(wait_queue_node_t *node) {
  if (!node)
    return;

  node->task = (task_t *)0;
  node->next = wait_queue_free_list;
  wait_queue_free_list = node;
}

static int task_id_is_active(uint32_t id) {
  uint32_t i;

  if (id == 0u)
    return 0;

  for (i = 0; i < task_count; i++) {
    if (task_table[i].state != TASK_DEAD && task_table[i].state != TASK_FREE &&
        task_table[i].id == id)
      return 1;
  }

  return 0;
}

static task_t *task_find_free_slot(uint32_t *out_index) {
  uint32_t i;

  for (i = 1; i < TASK_MAX_COUNT; i++) {
    if (task_table[i].state == TASK_FREE) {
      if (out_index)
        *out_index = i;
      return &task_table[i];
    }
  }

  return (task_t *)0;
}

void wait_queue_init(wait_queue_t *wq) {
  if (!wq)
    return;

  wq->head = (wait_queue_node_t *)0;
  wq->tail = (wait_queue_node_t *)0;
}

void task_sleep_on(wait_queue_t *wq, isr_regs_t *regs) {
  wait_queue_node_t *node;
  task_t *self = task_get_current();
  uint32_t flags;

  if (!wq || !self || !regs)
    return;

  __asm__ volatile("pushfl; popl %0" : "=r"(flags));
  __asm__ volatile("cli");

  node = wait_queue_node_alloc();
  if (!node) {
    __asm__ volatile("sti");
    return;
  }

  node->next = (wait_queue_node_t *)0;

  node->task = self;
  if (wq->tail) {
    wq->tail->next = node;
  } else {
    wq->head = node;
  }
  wq->tail = node;

  self->state = TASK_BLOCKED;
  self->ticks = 0;

  while (self->state == TASK_BLOCKED) {
    __asm__ volatile("sti; hlt; cli");
  }
  if (flags & 0x200u) {
    __asm__ volatile("sti");
  }
}

void task_wake_up(wait_queue_t *wq) {
  wait_queue_node_t *node;
  uint32_t flags;

  if (!wq)
    return;

  __asm__ volatile("pushfl; popl %0" : "=r"(flags));
  __asm__ volatile("cli");

  node = wq->head;
  while (node) {
    wait_queue_node_t *next = node->next;
    if (node->task && node->task->state == TASK_BLOCKED) {
      node->task->state = TASK_READY;
      node->task->ticks = 0;
    }
    wait_queue_node_free(node);
    node = next;
  }

  wq->head = (wait_queue_node_t *)0;
  wq->tail = (wait_queue_node_t *)0;

  if (flags & 0x200u) {
    __asm__ volatile("sti");
  }
}

static void task_clear(task_t *task) {
  if (!task)
    return;

  task->id = 0;
  task->name[0] = '\0';
  task->state = TASK_FREE;
  task->esp = 0;
  task->eip = 0;
  task->eflags = 0;
  task->saved_regs.gs = 0;
  task->saved_regs.fs = 0;
  task->saved_regs.es = 0;
  task->saved_regs.ds = 0;
  task->saved_regs.edi = 0;
  task->saved_regs.esi = 0;
  task->saved_regs.ebp = 0;
  task->saved_regs.esp = 0;
  task->saved_regs.ebx = 0;
  task->saved_regs.edx = 0;
  task->saved_regs.ecx = 0;
  task->saved_regs.eax = 0;
  task->saved_regs.int_no = 0;
  task->saved_regs.err_code = 0;
  task->saved_regs.eip = 0;
  task->saved_regs.cs = 0;
  task->saved_regs.eflags = 0;
  task->saved_regs.user_esp = 0;
  task->saved_regs.user_ss = 0;
  task->page_dir = (uint32_t *)0;
  task->ticks = 0;
  task->time_slice = 0;
  task->total_ticks = 0;
  wait_queue_init(&task->ipc_wait_queue);
  wait_queue_init(&task->wait_queue);
  task->next = (task_t *)0;
  task_reset_queue(task);
}

static void task_reset_queue(task_t *task) {
  uint32_t i;

  if (!task)
    return;

  task->msg_head = 0;
  task->msg_tail = 0;
  task->msg_count = 0;

  for (i = 0; i < TASK_MSG_QUEUE_CAPACITY; i++) {
    task->msg_queue[i].sender_id = 0;
    task->msg_queue[i].type = 0;
    task->msg_queue[i].data1 = 0;
    task->msg_queue[i].data2 = 0;
  }
}

static task_t *task_find_next_ready_user(task_t *start) {
  task_t *iter;

  if (!start)
    return (task_t *)0;

  iter = start->next;
  while (iter && iter != start) {
    if (iter->id != IPC_TASK_KERNEL && iter->state == TASK_READY)
      return iter;
    iter = iter->next;
  }

  return (task_t *)0;
}

static void task_save_context(task_t *task, const isr_regs_t *regs) {
  if (!task || !regs)
    return;

  task->saved_regs.gs = regs->gs;
  task->saved_regs.fs = regs->fs;
  task->saved_regs.es = regs->es;
  task->saved_regs.ds = regs->ds;
  task->saved_regs.edi = regs->edi;
  task->saved_regs.esi = regs->esi;
  task->saved_regs.ebp = regs->ebp;
  task->saved_regs.esp = regs->esp;
  task->saved_regs.ebx = regs->ebx;
  task->saved_regs.edx = regs->edx;
  task->saved_regs.ecx = regs->ecx;
  task->saved_regs.eax = regs->eax;
  task->saved_regs.int_no = regs->int_no;
  task->saved_regs.err_code = regs->err_code;
  task->saved_regs.eip = regs->eip;
  task->saved_regs.cs = regs->cs;
  task->saved_regs.eflags = regs->eflags;
  task->saved_regs.user_esp = regs->user_esp;
  task->saved_regs.user_ss = regs->user_ss;
  task->esp = regs->user_esp;
  task->eip = regs->eip;
  task->eflags = regs->eflags;
}

void task_capture_context(task_t *task, const isr_regs_t *regs) {
  task_save_context(task, regs);
}

static void task_restore_context(task_t *task, isr_regs_t *regs) {
  if (!task || !regs)
    return;

  regs->gs = task->saved_regs.gs;
  regs->fs = task->saved_regs.fs;
  regs->es = task->saved_regs.es;
  regs->ds = task->saved_regs.ds;
  regs->edi = task->saved_regs.edi;
  regs->esi = task->saved_regs.esi;
  regs->ebp = task->saved_regs.ebp;
  regs->esp = task->saved_regs.esp;
  regs->ebx = task->saved_regs.ebx;
  regs->edx = task->saved_regs.edx;
  regs->ecx = task->saved_regs.ecx;
  regs->eax = task->saved_regs.eax;
  regs->int_no = task->saved_regs.int_no;
  regs->err_code = task->saved_regs.err_code;
  regs->eip = task->saved_regs.eip;
  regs->cs = task->saved_regs.cs;
  regs->eflags = task->saved_regs.eflags;
  regs->user_esp = task->saved_regs.user_esp;
  regs->user_ss = task->saved_regs.user_ss;
  if (task->page_dir) {
    paging_load_cr3((uint32_t)task->page_dir);
  }

}

void task_set_current(task_t *task) {
  if (!task)
    return;

  if (current_task && current_task != task &&
      current_task->state == TASK_RUNNING) {
    current_task->state = TASK_READY;
  }

  task->state = TASK_RUNNING;
  current_task = task;
}

int task_kill(uint32_t id) {
  task_t *task = task_get_by_id(id);
  wait_queue_node_t *node;

  if (!task || task->id == IPC_TASK_KERNEL || task->state == TASK_DEAD)
    return -1;

  node = task->ipc_wait_queue.head;
  while (node) {
    wait_queue_node_t *next = node->next;
    wait_queue_node_free(node);
    node = next;
  }
  task->ipc_wait_queue.head = (wait_queue_node_t *)0;
  task->ipc_wait_queue.tail = (wait_queue_node_t *)0;

  // Unlink from circular linked list
  task_t *prev = task;
  while (prev->next != task) {
      prev = prev->next;
  }

  if (prev == task) {
      // Only one task left in the system, handle carefully or don't unlink kernel task
  } else {
      prev->next = task->next;
  }

  // If the current executing task is the one being killed, update current_task pointer safely
  if (task_get_current() == task) {
      // Force next selection to prevent pointing to a dead task
      // current_task = task->next;
  }

  task->state = TASK_DEAD; // Cleanup will mark slot reusable
  task->ticks = 0;
  task_wake_up(&task->wait_queue);
  task_wake_up(&task->ipc_wait_queue);
  task_reset_queue(task);
  return 0;
}

void task_cleanup(uint32_t task_id) {
  task_t *task = task_get_by_id(task_id);
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_white = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
  task_t *preserved_next = (task_t *)0;

  if (!task || task->id == IPC_TASK_KERNEL || task->state != TASK_DEAD)
    return;

  preserved_next = task->next;

  paging_free_directory(task->page_dir);

  if (current_task == task)
    current_task = task_get_by_id(IPC_TASK_KERNEL);

  task_clear(task);
  task->next = preserved_next;

  vga_print("[KERNEL] Gorev ", col_cyan);
  vga_print_num(task_id, col_white);
  vga_print(" bellegi temizlendi.\n", col_cyan);
}

/* Mevcut görev disinda calisabilecek task var mi? */
static int scheduler_has_other_runnable(void) {
  task_t *iter;

  if (!current_task)
    return 0;

  iter = current_task->next;
  while (iter && iter != current_task) {
    if (iter->id != IPC_TASK_KERNEL &&
      (iter->state == TASK_READY || iter->state == TASK_RUNNING))
      return 1;
    iter = iter->next;
  }

  return 0;
}

/* ============================================================ */
/*                  GÖREV BAŞLATMA                              */
/* ============================================================ */

/*
 * task_init - Kernel Task'ı (Task 0) başlatır.
 *
 * Mevcut kernel akışı bir "task" olarak kaydedilir.
 * Bu, context switch altyapısının temelini oluşturur.
 *
 * Çağrılma zamanı: Timer aktif edilmeden önce.
 */
void task_init(void) {
  uint32_t i;

  wait_queue_pool_init();

  for (i = 0; i < TASK_MAX_COUNT; i++) {
    task_clear(&task_table[i]);
  }

  /* Kernel Task'ı sıfırla */
  task_table[0].id = IPC_TASK_KERNEL;
  k_strncpy(task_table[0].name, "kernel", 16u);
  task_table[0].state = TASK_RUNNING;

  /* ESP şu anki yığın işaretçisi (bu fonksiyon çağrısı sırasında) */
  __asm__ volatile("mov %%esp, %0" : "=r"(task_table[0].esp));

  /* EFLAGS: pushf ile yığına it, pop ile oku */
  __asm__ volatile("pushfl; popl %0" : "=r"(task_table[0].eflags));

  /* EIP: bu fonksiyonun dönüş adresi ≈ kernel main'deki sonraki komut */
  /* Context switch sırasında güncellenir */
  task_table[0].eip = 0;

  /* Sayfa dizini: şu an CR3'teki değer */
  __asm__ volatile("mov %%cr3, %%eax; mov %%eax, %0"
                   : "=m"(task_table[0].page_dir)
                   :
                   : "eax");

  /* Zamanlama */
  task_table[0].ticks = 0;
  task_table[0].time_slice = 10; /* 10 tik = 100ms time slice */
  task_table[0].total_ticks = 0;

  /* Döngüsel liste: sadece bir görev, kendine işaret eder */
  task_table[0].next = &task_table[0];

  current_task = &task_table[0];
  task_count = 1;
}

int task_create_user(uint32_t id, const char *name, uint32_t entry_point,
                     uint32_t user_stack_top, uint32_t *page_dir) {
  task_t *task;
  task_t *tail;
  task_t *preserved_next;
  uint32_t slot_index;
  uint32_t assigned_id;
  int needs_link;

  if (!page_dir)
    return -1;

  task = task_find_free_slot(&slot_index);
  if (!task)
    return -1;

  assigned_id = (id != 0u) ? id : slot_index;
  if (task_id_is_active(assigned_id))
    return -1;

  preserved_next = task->next;
  needs_link = (preserved_next == (task_t *)0);
  task_clear(task);
  task->id = assigned_id;
  k_strncpy(task->name, name ? name : "?", 16u);
  task->state = TASK_READY;
  task->page_dir = page_dir;
  task->esp = user_stack_top;
  task->eip = entry_point;
  task->eflags = 0x202;
  task->time_slice = 10;
  task->saved_regs.gs = GDT_USER_DATA_SEG | 0x03u;
  task->saved_regs.fs = GDT_USER_DATA_SEG | 0x03u;
  task->saved_regs.es = GDT_USER_DATA_SEG | 0x03u;
  task->saved_regs.ds = GDT_USER_DATA_SEG | 0x03u;
  task->saved_regs.edi = 0;
  task->saved_regs.esi = 0;
  task->saved_regs.ebp = user_stack_top;
  task->saved_regs.esp = user_stack_top;
  task->saved_regs.ebx = 0;
  task->saved_regs.edx = 0;
  task->saved_regs.ecx = 0;
  task->saved_regs.eax = 0;
  task->saved_regs.int_no = 0;
  task->saved_regs.err_code = 0;
  task->saved_regs.eip = entry_point;
  task->saved_regs.cs = GDT_USER_CODE_SEG | 0x03u;
  task->saved_regs.eflags = 0x202;
  task->saved_regs.user_esp = user_stack_top;
  task->saved_regs.user_ss = GDT_USER_DATA_SEG | 0x03u;

  if (needs_link) {
    tail = &task_table[0];
    while (tail->next != &task_table[0]) {
      tail = tail->next;
    }

    tail->next = task;
    task->next = &task_table[0];
  } else {
    task->next = preserved_next;
  }

  if (slot_index >= task_count)
    task_count = slot_index + 1u;

  return (int)task->id;
}

/* ============================================================ */
/*                  ZAMANLAYICI (Scheduler)                     */
/* ============================================================ */

/*
 * scheduler - Timer interrupt'ında her tik çağrılır.
 *
 * Şu anki implementasyon:
 *   - Aktif görevin tik sayacını artırır.
 *   - İleride: round-robin ile diğer göreve geçer.
 *
 * regs: IRQ anındaki CPU durumu (ileride context switch için)
 */
void scheduler(isr_regs_t *regs) {
  task_t *next;

  if (!current_task)
    return;

  if (current_task->state != TASK_RUNNING) {
    next = task_find_next_ready_user(current_task);
    if (next) {
      task_switch_context(next, regs);
    }
    return;
  }

  /* Tek runnable task varsa slicing/switch islemlerini atla. */
  if (!scheduler_has_other_runnable()) {
    current_task->total_ticks++;
    return;
  }

  current_task->ticks++;
  current_task->total_ticks++;

  /*
   * Zaman dilimi bitti mi?
   * Şu an sadece 1 görev (kernel) olduğu için
   * gerçek context switch yapılmıyor.
   */
  if (current_task->ticks >= current_task->time_slice) {
    current_task->ticks = 0;

    /* Bir sonraki READY görevi bul (BLOCKED/DEAD/SLEEPING olanları atla) */
    next = task_find_next_ready_user(current_task);

    /* Uygun görev bulunamadı → mevcut görevde kal */
    if (!next)
      return;

    task_switch_context(next, regs);
  }
}

void scheduler_preempt(task_t *preferred, isr_regs_t *regs) {
  if (!preferred)
    return;

  if (regs) {
    task_switch_context(preferred, regs);
    return;
  }

  if (preferred != current_task || preferred->state != TASK_RUNNING) {
    preferred->ticks = 0;
    task_set_current(preferred);
  }
}

void task_switch_context(task_t *next, isr_regs_t *regs) {
  if (!next || !regs)
    return;

  if (current_task && current_task != next) {
    if ((regs->cs & 0x3) == 0x3 && current_task->id != IPC_TASK_KERNEL) {
      task_save_context(current_task, regs);
      if (current_task->state == TASK_RUNNING) {
        current_task->state = TASK_READY;
      }
    } else if (current_task->id == IPC_TASK_KERNEL &&
               current_task->state == TASK_RUNNING) {
      current_task->state = TASK_READY;
    }
  }

  next->ticks = 0;
  next->state = TASK_RUNNING;
  current_task = next;
  task_restore_context(next, regs);
}

/* ============================================================ */
/*                  YARDIMCI FONKSIYONLAR                       */
/* ============================================================ */

task_t *task_get_current(void) { return current_task; }

uint32_t task_get_count(void) { return task_count; }

task_t *task_get_next_ready_user(void) {
  if (!current_task)
    return (task_t *)0;
  return task_find_next_ready_user(current_task);
}

task_t *task_get_by_id(uint32_t id) {
  uint32_t i;

  for (i = 0; i < task_count; i++) {
    if (task_table[i].state != TASK_FREE && task_table[i].id == id)
      return &task_table[i];
  }

  return (task_t *)0;
}

task_t *task_get_by_index(uint32_t index) {
  if (index >= task_count)
    return (task_t *)0;
  return &task_table[index];
}

int task_mailbox_send(uint32_t target_id, const message_t *msg) {
  uint32_t flags;
  __asm__ volatile("pushfl; popl %0" : "=r"(flags));
  __asm__ volatile("cli");

  task_t *target = task_get_by_id(target_id);
  if (!target || !msg || target->msg_count >= TASK_MSG_QUEUE_CAPACITY) {
    if (flags & 0x200u) __asm__ volatile("sti");
    return -1;
  }

  message_t *slot = &target->msg_queue[target->msg_tail];
  slot->sender_id = msg->sender_id;
  slot->type = msg->type;
  slot->data1 = msg->data1;
  slot->data2 = msg->data2;
  target->msg_tail = (target->msg_tail + 1u) % TASK_MSG_QUEUE_CAPACITY;
  target->msg_count++;

  task_wake_up(&target->ipc_wait_queue);

  if (flags & 0x200u) __asm__ volatile("sti");
  return 0;
}

int task_mailbox_receive(uint32_t task_id, message_t *out_msg) {
  uint32_t flags;
  __asm__ volatile("pushfl; popl %0" : "=r"(flags));
  __asm__ volatile("cli");

  task_t *task = task_get_by_id(task_id);
  if (!task || !out_msg || task->msg_count == 0) {
    if (flags & 0x200u) __asm__ volatile("sti");
    return -1;
  }

  const message_t *slot = &task->msg_queue[task->msg_head];
  out_msg->sender_id = slot->sender_id;
  out_msg->type = slot->type;
  out_msg->data1 = slot->data1;
  out_msg->data2 = slot->data2;

  task->msg_head = (task->msg_head + 1u) % TASK_MSG_QUEUE_CAPACITY;
  task->msg_count--;

  if (flags & 0x200u) __asm__ volatile("sti");
  return 0;
}

int task_mailbox_has_message(uint32_t task_id) {
  task_t *task = task_get_by_id(task_id);
  if (!task)
    return 0;
  return task->msg_count ? 1 : 0;
}
