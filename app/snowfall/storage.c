/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "snow.h"
#include <stddef.h>
/* Four final project sectors, two alternating 8 KiB records. A foreign
   project in either sector of a record makes that record read-only. */
enum { BASE = 12 * 4096, SPAN = 8192, MAGIC = 0x574f4e53 };
typedef struct {
  uint32_t magic, generation, size, crc;
} Header;
static uint32_t update_crc(uint32_t v, const uint8_t *p, size_t n) {
  while (n--) {
    v ^= *p++;
    for (int i = 0; i < 8; i++)
      v = (v >> 1) ^ ((0u - (v & 1)) & 0xedb88320u);
  }
  return v;
}
static Header slots[2];
static int latest = -1;
static int bank_size(size_t size) {
  return size == sizeof(Bank) || size == offsetof(Bank, distant) || size == offsetof(Bank, fx);
}
int settings_load(void *dst, size_t bytes) {
  latest = -1;
  if (bytes != sizeof(Bank) || fm1_flash_size() < BASE + 2 * SPAN)
    return -1;
  for (int j = 0; j < 2; j++) {
    Header *h = &slots[j];
    unsigned at = BASE + j * SPAN;
    if (fm1_flash_read(at, h, sizeof *h) || h->magic != MAGIC || !bank_size(h->size))
      continue;
    if (fm1_flash_read(at + sizeof *h, dst, h->size) || ~update_crc(~0u, dst, h->size) != h->crc)
      continue;
    if (latest < 0 || (int32_t)(h->generation - slots[latest].generation) > 0)
      latest = j;
  }
  if (latest < 0 || fm1_flash_read(BASE + latest * SPAN + sizeof(Header), dst, slots[latest].size))
    return -1;
  return (int)slots[latest].size;
}
static int writable(unsigned at) {
  uint32_t buf[32];
  for (unsigned part = 0; part < SPAN; part += sizeof buf) {
    if (fm1_flash_read(at + part, buf, sizeof buf))
      return 0;
    if (!part && buf[0] == MAGIC && bank_size(buf[2])) {
      // Validate the previous body before treating both sectors as ours.
      uint32_t old = buf[3], v = ~0u;
      unsigned bytes = buf[2];
      for (unsigned i = 0; i < bytes; i += sizeof buf) {
        size_t n = bytes - i;
        if (n > sizeof buf)
          n = sizeof buf;
        if (fm1_flash_read(at + sizeof(Header) + i, buf, n))
          return 0;
        v = update_crc(v, (uint8_t *)buf, n);
      }
      return old == ~v;
    }
    for (unsigned i = 0; i < 32; i++)
      if (buf[i] != ~0u)
        return 0;
  }
  return 1;
}
int settings_save(const void *src, size_t bytes) {
  if (bytes != sizeof(Bank) || fm1_flash_size() < BASE + 2 * SPAN)
    return -1;
  int j = latest == 0 ? 1 : 0;
  unsigned at = BASE + j * SPAN;
  if (!writable(at))
    return -1;
  Header h = {MAGIC, latest < 0 ? 1 : slots[latest].generation + 1, bytes, ~update_crc(~0u, src, bytes)};
  if (fm1_flash_erase(at) || fm1_flash_erase(at + 4096) || fm1_flash_write(at + sizeof h, src, bytes) ||
      fm1_flash_write(at, &h, sizeof h))
    return -1;
  slots[j] = h;
  latest = j;
  return 0;
}
