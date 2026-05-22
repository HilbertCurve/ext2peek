#include <ext2fs/ext2_fs.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>

#define EXT2_S_IFMT  0xF000
#define EXT2_S_IFREG 0x8000
#define EXT2_S_IFDIR 0x4000

typedef struct ll_node_s {
    void *val;
    struct ll_node_s *next;
    struct ll_node_s *prev;
} ll_node;

typedef struct ll_s {
    int size;
    ll_node *front, *back;
} ll;

void ll_init(ll *list) {
    memset(list, 0, sizeof(ll));
}

void ll_push_back(ll *list, void *v) {
    ll_node *node = (ll_node *)malloc(sizeof(ll_node));
    node->val = v;

    node->next = NULL;
    node->prev = list->back;
    if (list->back)
        list->back->next = node;

    list->back = node;
    if (!list->front)
        list->front = node;
    list->size++;
}

void ll_push_front(ll *list, void *v) {
    ll_node *node = (ll_node *)malloc(sizeof(ll_node));
    node->val = v;

    node->next = list->front;
    node->prev = NULL;
    if (list->front)
        list->front->prev = node;

    list->front = node;
    if (!list->back)
        list->back = node;
    list->size++;
}

void *ll_pop_back(ll *list) {
    ll_node *back = list->back;
    if (!back) return NULL;
    void *ret = back->val;

    list->back = back->prev;
    if (list->back) {
        list->back->next = NULL;
    }
    list->size--;
    if (!list->size)
        list->front = NULL;

    free(back);

    return ret;
}

// takes care of automatic freeing
void *ll_pop_front(ll *list) {
    ll_node *front = list->front;
    if (!front) return NULL;
    void *ret = front->val;
    
    list->front = front->next;
    if (list->front) {
        list->front->prev = NULL;
    }
    list->size--;
    if (!list->size) {
        list->back = NULL;
    }

    free(front);

    return ret;
}

void ll_destroy(ll *list) {
    while (list->size) {
        free(ll_pop_front(list));
    }
}


void read_block(int fd, uint32_t block_num, uint32_t block_size, char *dest) {
  unsigned long pos = block_num * block_size;
  if (lseek(fd, pos, SEEK_SET) != pos) {
    perror("File seek failed\n");
    exit(1);
  }

  int res = read(fd, dest, block_size);
  if (res == -1) {
    perror("File read failed\n");
    exit(1);
  }
}

void print_ranges(char *bm, uint32_t offset, uint32_t count, bool inodes) {
  uint32_t low = 0, high = 0;
  bool first_print = true;
  for (int i = 0; i < count; i++) {
    // extract bit
    bool block_free = (bm[i / 8] & (0b1 << (i % 8))) == 0;
    if (block_free) {
      high++;
    } else {
      if (low != high) {
        if (inodes)
          printf("%s%u-%u", !first_print ? ", " : "", low+1, high);
        else
          printf("%s%u-%u", !first_print ? ", " : "", low, high-1);

        first_print = false;
      }
      low = ++high;
    }
  }
  if (low != high) {
    if (inodes) {
      printf("%s%u-%u", !first_print ? ", " : "", low+1, high+1);
    } else {
      printf("%s%u-%u", !first_print ? ", " : "", low, high);
    }
  }
  printf("\n");
}

void print_info(struct ext2_super_block *sb, int fd) {
  printf("--General File System Information--\n");
  uint32_t block_size = 1024 << sb->s_log_block_size;
  printf("Block Size in Bytes: %u\n", block_size);
  printf("Total Number of Blocks: %u\n", sb->s_blocks_count);
  uint32_t disk_size = block_size * sb->s_blocks_count;
  printf("Disk Size in Bytes: %u\n", disk_size);
  printf("Maximum Number of Blocks Per Group: %u\n", sb->s_blocks_per_group);
  printf("Inode Size in Bytes: %u\n", sb->s_inode_size);
  printf("Number of Inodes Per Group: %u\n", sb->s_inodes_per_group);
  uint32_t inode_blocks_per_group = sb->s_inodes_per_group * sb->s_inode_size / block_size;
  printf("Number of Inode Blocks Per Group: %u\n", inode_blocks_per_group);
  uint32_t num_groups = ceil((float)sb->s_blocks_count / (float)sb->s_blocks_per_group);
  printf("Number of Groups: %u\n", num_groups);
  
  // repeat this for each block...
  printf("\n--Individual Group Information--\n");
  struct ext2_group_desc *gd = malloc(sizeof(struct ext2_group_desc));
  char *bm = malloc(block_size);
  for (int offset = block_size, i = 0; offset <= num_groups * block_size; offset += block_size, ++i) {
    printf("-Group %u-\n", i);
    // set position in filesystem to n'th block
    if (lseek(fd, offset, SEEK_SET) != offset) {
      perror("File seek failed\n");
      exit(1);
    }
    int rv = read(fd, gd, sizeof(struct ext2_group_desc));
    if (rv == -1) {
      perror("File read failed\n");
      exit(1);
    }
    
    uint32_t min_block, max_block;

    min_block = sb->s_first_data_block + i * sb->s_blocks_per_group;
    max_block = i != num_groups - 1 ? sb->s_blocks_per_group * (i + 1) - 1 : sb->s_blocks_count - 1;

    printf("Block IDs: %u-%u\n", min_block, max_block);

    printf("Block Bitmap Block ID: %u\n", gd->bg_block_bitmap);
    printf("Inode Bitmap Block ID: %u\n", gd->bg_inode_bitmap);
    printf("Inode Table Block ID: %u\n", gd->bg_inode_table);
    printf("Number of Free Blocks: %u\n", gd->bg_free_blocks_count);
    printf("Number of Free Inodes: %u\n", gd->bg_free_inodes_count);
    printf("Number of Directories: %u\n", gd->bg_used_dirs_count);

    read_block(fd, gd->bg_block_bitmap, block_size, bm);
    // potentially dubious; what if num_blocks < block_size??
    printf("Free Block IDs: ");
    print_ranges(bm, min_block, max_block, false);

    memset(bm, 0, block_size);

    read_block(fd, gd->bg_inode_bitmap, block_size, bm);
    printf("Free Inode IDs: ");
    print_ranges(bm, 1, sb->s_inodes_per_group - 1, true);

  }
  free(bm);
  free(gd);
}

void print_root(struct ext2_super_block *sb, int fd) {
  printf("--Root Directory Entries--\n");

  uint32_t block_size = 1024 << sb->s_log_block_size;
  struct ext2_dir_entry_2 *root_block = malloc(block_size);
  struct ext2_group_desc *gd = malloc(block_size);
  struct ext2_inode *inodes = malloc(block_size);

  read_block(fd, 1, block_size, (char *)gd);
  read_block(fd, gd->bg_inode_table, block_size, (char *)inodes);
  read_block(fd, inodes[1].i_block[0], block_size, (char *)root_block);

  struct ext2_dir_entry_2 *curr = root_block;
  uint32_t pos = 0;
  while (pos != block_size && curr->inode) {
    printf("Inode: %u\n", curr->inode);
    printf("Entry Length: %u\n", curr->rec_len);
    printf("Name Length: %u\n", curr->name_len);
    printf("File Type: %u\n", curr->file_type);
    printf("Name: %s\n", curr->name);
    printf("\n");
    // RAHH I LOVE POINTER ARITHMETIC!!!
    char *to_inc = (char *)curr;
    to_inc += curr->rec_len;
    pos += curr->rec_len;
    curr = (struct ext2_dir_entry_2 *)to_inc;
  }

  free(inodes);
  free(gd);
  free(root_block);
}

struct ll_queue_entry {
  uint32_t inode;
  uint32_t file_type;
  char filepath[512];
};

void put_dir_in_queue(struct ext2_inode *dir, ll *queue, char *curr_path, int fd, uint32_t block_size) {
  uint32_t filesize = dir->i_size;
  uint32_t traversed_bytes = 0;
  uint32_t block_count = dir->i_blocks;
  uint32_t covered_blocks = 0;
  struct ext2_dir_entry_2 *curr_entry = malloc(block_size);

  while (covered_blocks < block_count && traversed_bytes < filesize) {
    uint32_t block_id = dir->i_block[covered_blocks];
    read_block(fd, block_id, block_size, (char *)curr_entry);

    struct ext2_dir_entry_2 *ndir = curr_entry;
    while (traversed_bytes - covered_blocks * block_size < block_size) {
      if (!ndir->inode) break;

      if (ndir->file_type == EXT2_FT_REG_FILE || ndir->file_type == EXT2_FT_DIR) {
        if (strncmp(ndir->name, ".", 1) != 0 && strncmp(ndir->name, "..", 2) != 0) {
          struct ll_queue_entry *e = malloc(sizeof(struct ll_queue_entry));
          e->inode = ndir->inode;
          e->file_type = ndir->file_type;

          uint32_t offset = 0;
          memcpy(e->filepath, curr_path, strlen(curr_path));
          offset += strlen(curr_path);
          memcpy(e->filepath + offset, "/", 1);
          offset++;
          memcpy(e->filepath + offset, ndir->name, ndir->name_len);
          offset += ndir->name_len;
          *(e->filepath + offset) = 0;
          if (offset >= 512) {
            perror("Name overrun! This is a bug in this program.\n");
            exit(1);
          }

          ll_push_front(queue, e);
        }
      }

      // RAHH I LOVE POINTER ARITHMETIC!!!
      char *to_inc = (char *)ndir;
      to_inc += ndir->rec_len;
      traversed_bytes += ndir->rec_len;
      ndir = (struct ext2_dir_entry_2 *)to_inc;
    }

    covered_blocks++;
  }
  free(curr_entry);
}

uint32_t find_dir_block(struct ext2_dir_entry_2 *dir, struct ext2_inode *inodes) {
  return (inodes + (dir->inode - 1))->i_block[0];
}
uint32_t find_dir_size(struct ext2_dir_entry_2 *dir, struct ext2_inode *inodes) {
  return (inodes + (dir->inode - 1))->i_size;
}

void print_traverse(struct ext2_super_block *sb, int fd) {
  uint32_t block_size = 1024 << sb->s_log_block_size;
  uint32_t inodes_size = sb->s_inodes_per_group * sb->s_inode_size;
  uint32_t inode_blocks_per_group = inodes_size / block_size;
  struct ext2_group_desc *gd = malloc(block_size);
  struct ext2_inode *inodes = malloc(inode_blocks_per_group * block_size);

  read_block(fd, 1, block_size, (char *)gd);
  for (int i = 0; i < inode_blocks_per_group; i++) {
    read_block(fd, gd->bg_inode_table+i, block_size, ((char *)inodes) + block_size * i);
  }

  ll queue;
  ll_init(&queue);

  printf("/\n");
  put_dir_in_queue(&inodes[1], &queue, "", fd, block_size);

  while (queue.size) {
    struct ll_queue_entry *e = ll_pop_back(&queue);
    uint32_t inode = e->inode;
    uint32_t type = e->file_type;
    char name[512];
    memcpy(name, e->filepath, 512);
    free(e);

    struct ext2_inode *dir = &inodes[inode - 1];
    if (type == EXT2_FT_DIR) {
      if (strncmp(name, ".", 1) == 0 || strncmp(name, "..", 2) == 0)
        continue;

      put_dir_in_queue(dir, &queue, name, fd, block_size);
    }
    printf("%s\n", name);
  }

  free(inodes);
  free(gd);
}

struct metadata {
  uint32_t inode;
  uint32_t type;
};

void find_inode(struct ext2_inode *curr_dir, const char *token, int fd, uint32_t block_size, struct metadata *md) {
  uint32_t filesize = curr_dir->i_size;
  uint32_t traversed_bytes = 0;
  uint32_t block_count = curr_dir->i_blocks;
  uint32_t covered_blocks = 0;
  struct ext2_dir_entry_2 *curr_entry = malloc(block_size);

  md->inode = 0;
  md->type = EXT2_FT_UNKNOWN;

  while (covered_blocks < block_count && traversed_bytes < filesize) {
    uint32_t block_id = curr_dir->i_block[covered_blocks];
    read_block(fd, block_id, block_size, (char *)curr_entry);

    struct ext2_dir_entry_2 *ndir = curr_entry;
    while (traversed_bytes - covered_blocks * block_size < block_size) {
      if (!ndir->inode) break;

      if (strncmp(ndir->name, token, strlen(token)) == 0) {
        md->inode = ndir->inode;
        md->type = ndir->file_type;
        // RAHH I LOVE GOTO!!!
        // NESTED LOOPS IN C RAHH!!!
        goto cleanup;
      }

      // RAHH I LOVE POINTER ARITHMETIC!!!
      char *to_inc = (char *)ndir;
      to_inc += ndir->rec_len;
      traversed_bytes += ndir->rec_len;
      ndir = (struct ext2_dir_entry_2 *)to_inc;
    }

    covered_blocks++;
  }

cleanup:
  free(curr_entry);
}

void print_file(struct ext2_super_block *sb, int fd, char *filepath) {
  uint32_t block_size = 1024 << sb->s_log_block_size;
  uint32_t inodes_size = sb->s_inodes_per_group * sb->s_inode_size;
  uint32_t inode_blocks_per_group = inodes_size / block_size;
  struct ext2_group_desc *gd = malloc(block_size);
  struct ext2_inode *inodes = malloc(inode_blocks_per_group * block_size);

  read_block(fd, 1, block_size, (char *)gd);
  for (int i = 0; i < inode_blocks_per_group; i++) {
    read_block(fd, gd->bg_inode_table+i, block_size, ((char *)inodes) + block_size * i);
  }

  struct ext2_inode *curr_dir = &inodes[1];

  char *token = strtok(filepath, "/");
  struct metadata md;
  while (token) {
    find_inode(curr_dir, token, fd, block_size, &md);

    if (!md.inode) {
      printf("File %s doesn't exist.\n", filepath);
      exit(1);
    }

    char *prev_token = token;
    token = strtok(NULL, "/");

    if (token && md.type != EXT2_FT_DIR) {
      printf("%s is not a directory.\n", prev_token);
      exit(1);
    }

    curr_dir = &inodes[md.inode - 1];
  }

  uint32_t filesize = curr_dir->i_size;
  uint32_t covered_blocks = 0;
  char *curr_entry = malloc(block_size);
  uint32_t *indirect_block = NULL;

  uint32_t next_block = curr_dir->i_block[0];

  // Note: all file traversal routines MUST be modified to account for
  // bi-indirect/tri-indirect cases!
  while (next_block) {
    read_block(fd, next_block, block_size, curr_entry);

    uint32_t to_print = 0;
    if (filesize - covered_blocks * block_size >= block_size) {
      to_print = block_size;
    } else {
      to_print = filesize % block_size;
    }

    write(1, curr_entry, to_print);
    covered_blocks++;

    if (covered_blocks < 12) {
      next_block = curr_dir->i_block[covered_blocks];
    } else {
      if (!indirect_block) {
        indirect_block = malloc(block_size);
        read_block(fd, curr_dir->i_block[covered_blocks], block_size, (char *)indirect_block);
      }
      next_block = indirect_block[covered_blocks - 12];
    }
  }

  if (indirect_block)
    free(indirect_block);
  free(inodes);
  free(gd);
}

int main(int argc, const char *argv[]) {
  if (argc <= 2 || argc > 4) {
    printf("usage: ./fsa <diskname> OPTIONS\n");
    exit(1);
  }

  int fd = open(argv[1], O_RDONLY);
  if (fd == -1) {
    perror("disk_image_file open failed\n");
    exit(1);
  }
  
  /*skip the boot info - the first 1024 bytes - using the lseek*/
  if (lseek(fd, 1024, SEEK_CUR) != 1024) {
    perror("File seek failed\n");
    exit(1);
  }

  struct ext2_super_block *sb = malloc(sizeof(struct ext2_super_block));

  if (sb == NULL) {
    fprintf (stderr, "%s: Error in malloc\n", "sb");
    exit(1);
  }

  int rv = read(fd, sb, sizeof(struct ext2_super_block));
  if (rv == -1) {
    perror("File read failed\n");
    exit(1);
  }

  if (strncmp(argv[2], "-info", 5) == 0) {
    print_info(sb, fd);
  } else if (strncmp(argv[2], "-root", 5) == 0) {
    print_root(sb, fd);
  } else if (strncmp(argv[2], "-traverse", 9) == 0) {
    print_traverse(sb, fd);
  } else if (strncmp(argv[2], "-file", 5) == 0) {
    if (argc != 4) {
      printf("usage: ./fsa <diskname> -file FILEPATH\n");
      exit(1);
    }
    char *filepath = strdup(argv[3]);
    print_file(sb, fd, filepath);
    free(filepath);
  }

  free(sb);
}

