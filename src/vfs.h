#ifndef VFS_H
#define VFS_H

#include <stdint.h>

typedef struct dirent {
  char name[128];
  uint32_t inode;
} dirent_t;

typedef struct vfs_node vfs_node_t;

typedef struct {
  char name[32];
  vfs_node_t *fs_root;
} mount_point_t;

typedef struct vfs_node {
  char name[128];
  uint32_t flags;
  uint32_t size;
  uint32_t inode;

  uint32_t (*read)(struct vfs_node *node, uint32_t offset, uint32_t size,
                   uint8_t *buffer);
  uint32_t (*write)(struct vfs_node *node, uint32_t offset, uint32_t size,
                    uint8_t *buffer);
  void (*open)(struct vfs_node *node);
  void (*close)(struct vfs_node *node);
  struct dirent *(*readdir)(struct vfs_node *node, uint32_t index);
  struct vfs_node *(*finddir)(struct vfs_node *node, char *name);
} vfs_node_t;

#define FS_FILE 0x01u
#define FS_DIRECTORY 0x02u
#define FS_BLOCKDEVICE 0x04u

extern vfs_node_t *fs_root;

uint32_t vfs_read(vfs_node_t *node, uint32_t offset, uint32_t size,
                  uint8_t *buffer);
uint32_t vfs_write(vfs_node_t *node, uint32_t offset, uint32_t size,
                   uint8_t *buffer);
void vfs_open(vfs_node_t *node);
void vfs_close(vfs_node_t *node);
struct dirent *vfs_readdir(vfs_node_t *node, uint32_t index);
struct vfs_node *vfs_finddir(vfs_node_t *node, char *name);
void vfs_init(void);
void vfs_mount(char *name, vfs_node_t *fs_root);

#endif
