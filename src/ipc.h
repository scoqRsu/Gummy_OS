/*
 * Gummy OS - IPC Mesajlasma Tanimlari
 *
 * Ring 0 (kernel) ve Ring 3 moduller arasinda
 * int 0x80 tabanli paket mesajlasma icin ortak yapi.
 */

#ifndef IPC_H
#define IPC_H

#include <stdint.h>

/* Sabit task kimlikleri */
#define IPC_TASK_KERNEL   0
#define IPC_TASK_KEYBOARD 1
#define IPC_TASK_MOUSE    2
#define IPC_TASK_WM       3
#define IPC_TASK_SHELL    4

/* Mesaj turleri */
#define IPC_MSG_PING 1
#define IPC_MSG_PONG 2
#define IPC_MSG_KEYPRESS 3
#define IPC_MSG_HARDWARE_IRQ 4
#define IPC_MSG_MOUSE_EVENT  5

/* WM API Mesajlari */
#define IPC_MSG_WM_CREATE_WINDOW 10
#define IPC_MSG_WM_DRAW_RECT     11
#define IPC_MSG_WM_DRAW_TEXT     12
#define IPC_MSG_WM_FLUSH         13

/* Kisa isim: donanim IRQ bildirim mesaji */
#define MSG_HARDWARE_IRQ IPC_MSG_HARDWARE_IRQ
#define MSG_KEYPRESS IPC_MSG_KEYPRESS

/* Standart IPC paketi */
typedef struct {
  uint32_t sender_id;
  uint32_t type;
  uint32_t data1;
  uint32_t data2;
} message_t;

#endif /* IPC_H */
