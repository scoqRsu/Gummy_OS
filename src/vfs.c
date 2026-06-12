#include "vfs.h"

#include "pmm.h"

vfs_node_t *fs_root = 0;

mount_point_t mount_points[4];

static int kstrcmp(const char *left, const char *right) {
  while (*left != '\0' && *right != '\0') {
    if (*left != *right)
      return (int)((unsigned char)*left - (unsigned char)*right);
    left++;
    right++;
  }

  return (int)((unsigned char)*left - (unsigned char)*right);
}

void vfs_mount(char *name, vfs_node_t *fs_root) {
  for (int i = 0; i < 4; i++) {
    if (mount_points[i].fs_root == 0) {
      int j = 0;
      while (name[j] != '\0' && j < 31) {
        mount_points[i].name[j] = name[j];
        j++;
      }
      mount_points[i].name[j] = '\0';
      mount_points[i].fs_root = fs_root;
      return;
    }
  }
}

uint32_t vfs_read(vfs_node_t *node, uint32_t offset, uint32_t size,
                  uint8_t *buffer) {
  if (node && node->read)
    return node->read(node, offset, size, buffer);
  return 0u;
}

uint32_t vfs_write(vfs_node_t *node, uint32_t offset, uint32_t size,
                   uint8_t *buffer) {
  if (node && node->write)
    return node->write(node, offset, size, buffer);
  return 0u;
}

void vfs_open(vfs_node_t *node) {
  if (node && node->open)
    node->open(node);
}

void vfs_close(vfs_node_t *node) {
  if (node && node->close)
    node->close(node);
}

struct dirent *vfs_readdir(vfs_node_t *node, uint32_t index) {
  if (node && node->readdir)
    return node->readdir(node, index);
  return 0;
}

#include "gpt.h"

extern vfs_node_t *sda_node;

struct vfs_node *vfs_finddir(vfs_node_t *node, char *name) {
  char *search_name = name;

  /* "/" veya "." istegi geldiginde dogrudan fs_root'u dondur */
  if (name[0] == '/' && name[1] == '\0') return fs_root;
  if (name[0] == '.' && name[1] == '\0') return fs_root;

  if (search_name[0] == '/') {
    search_name++;
  }

  if (node == fs_root) {
    for (int i = 0; i < 4; i++) {
      if (mount_points[i].fs_root != 0 &&
          kstrcmp(mount_points[i].name, search_name) == 0) {
        return mount_points[i].fs_root;
      }
    }
  }

  /* /dev/sda kontrolu */
  if (sda_node) {
    int is_sda = 0;
    if (name[0] == 's' && name[1] == 'd' && name[2] == 'a' && name[3] == '\0') is_sda = 1;
    if (name[0] == 'd' && name[1] == 'e' && name[2] == 'v' && name[3] == '/' && name[4] == 's' && name[5] == 'd' && name[6] == 'a' && name[7] == '\0') is_sda = 1;
    if (name[0] == '/' && name[1] == 'd' && name[2] == 'e' && name[3] == 'v' && name[4] == '/' && name[5] == 's' && name[6] == 'd' && name[7] == 'a' && name[8] == '\0') is_sda = 1;
    if (is_sda) return sda_node;
  }

  /* /dev/sda1 .. /dev/sda8 kontrolu (GPT partition node'lari) */
  if (gpt_get_partition_count() > 0) {
    /* "sda1" .. "sda8" deseni */
    if (name[0] == 's' && name[1] == 'd' && name[2] == 'a' && name[3] >= '1' && name[3] <= '8' && name[4] == '\0') {
      uint32_t idx = (uint32_t)(name[3] - '1');
      vfs_node_t *pnode = gpt_get_partition(idx);
      if (pnode) return pnode;
    }
    /* "dev/sda1" deseni */
    if (name[0] == 'd' && name[1] == 'e' && name[2] == 'v' && name[3] == '/' && name[4] == 's' && name[5] == 'd' && name[6] == 'a' && name[7] >= '1' && name[7] <= '8' && name[8] == '\0') {
      uint32_t idx = (uint32_t)(name[7] - '1');
      vfs_node_t *pnode = gpt_get_partition(idx);
      if (pnode) return pnode;
    }
    /* "/dev/sda1" deseni */
    if (name[0] == '/' && name[1] == 'd' && name[2] == 'e' && name[3] == 'v' && name[4] == '/' && name[5] == 's' && name[6] == 'd' && name[7] == 'a' && name[8] >= '1' && name[8] <= '8' && name[9] == '\0') {
      uint32_t idx = (uint32_t)(name[8] - '1');
      vfs_node_t *pnode = gpt_get_partition(idx);
      if (pnode) return pnode;
    }
  }

  if (node && node->finddir)
    return node->finddir(node, name);
  return 0;
}

void vfs_init(void) {
  vfs_node_t *root = (vfs_node_t *)pmm_alloc_block();
  if (!root)
    return;

  for (uint32_t i = 0; i < sizeof(root->name); i++)
    root->name[i] = '\0';

  root->name[0] = '/';
  root->flags = FS_DIRECTORY;
  root->size = 0u;
  root->inode = 0u;
  root->read = 0;
  root->write = 0;
  root->open = 0;
  root->close = 0;
  root->readdir = 0;
  root->finddir = 0;

  fs_root = root;

  for (int i = 0; i < 4; i++) {
    mount_points[i].fs_root = 0;
  }
}
