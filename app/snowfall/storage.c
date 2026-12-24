/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "snow.h"
#include <stddef.h>
/* Four final project sectors, two alternating 8 KiB records. A project saved
   by FM1 Open in either sector of a record makes that record read-only. */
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
// Only a project saved by FM1 Open is worth keeping. Anything else in these
// sectors is code left behind by a larger firmware, or our own interrupted
// save. The header is the one in app/project.c: magic, generation, target
// sector, CRC and a commit word that is cleared last.
static int occupied(unsigned at) {
  for (unsigned part = 0; part < SPAN; part += 4096) {
    uint32_t h[5];
    if (fm1_flash_read(at + part, h, sizeof h))
      return 1;
    uint32_t kind = h[0] & 0xffffffu, version = h[0] >> 24;
    int project = kind == 0x504d46u || kind == 0x534d46u; // "FMP" or "FMS"
    if (project && version >= '0' && version <= '9' && h[2] == (at + part) / 4096 && !h[4])
      return 1;
  }
  return 0;
}
int settings_save(const void *src, size_t bytes) {
  if (bytes != sizeof(Bank) || fm1_flash_size() < BASE + 2 * SPAN)
    return -1;
  int j = latest == 0 ? 1 : 0;
  unsigned at = BASE + j * SPAN;
  if (occupied(at))
    return -1;
  Header h = {MAGIC, latest < 0 ? 1 : slots[latest].generation + 1, bytes, ~update_crc(~0u, src, bytes)};
  if (fm1_flash_erase(at) || fm1_flash_erase(at + 4096) || fm1_flash_write(at + sizeof h, src, bytes) ||
      fm1_flash_write(at, &h, sizeof h))
    return -1;
  slots[j] = h;
  latest = j;
  return 0;
}
