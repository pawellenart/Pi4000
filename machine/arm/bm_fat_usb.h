/* bm_fat_usb.h - Pi4000 v1.57: the USB stick's FAT (bm_fat_usb.c), the same
 * functions as bm_fat.h with ufat_ for bm_fat_.
 * SPDX-License-Identifier: MIT
 */
#ifndef BM_FAT_USB_H
#define BM_FAT_USB_H
#include "bm_fat.h"
int ufat_mount(int nth);
int ufat_is_exfat(void);
int ufat_find(const char *path, bm_file_t *out);
int ufat_list_dir(const bm_file_t *dir, int (*cb)(const bm_file_t *f, void *ctx), void *ctx);
int ufat_read_at(const bm_file_t *f, uint64_t off, void *buf, uint32_t len);
int ufat_runs(const bm_file_t *f, uint32_t *start, uint32_t *count, int max);
void ufat_invalidate(void);
int ufat_space(uint64_t *total, uint64_t *free);
int ufat_label(char *out, int max);
int ufat_dev_read(uint32_t lba, uint32_t count, void *buf);
#endif
