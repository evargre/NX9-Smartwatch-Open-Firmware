/* NX9: orden de solo lectura  [0x1C][direccion LE 4][longitud 1] */
#ifndef NX9_READ_H
#define NX9_READ_H
#include <stdint.h>
#define NX9_OP_READ     0x1C
#define NX9_FLASH_START 0x00800000u
#define NX9_FLASH_END   0x00900000u  /* 1 MB */
#define NX9_MAX_READ    128u
static inline int nx9_parse_read(const uint8_t *p, uint16_t n, uint32_t *addr, uint8_t *len)
{
    if (n != 6 || p[0] != NX9_OP_READ) { return 0; }
    *addr = (uint32_t)p[1] | (uint32_t)p[2] << 8 | (uint32_t)p[3] << 16 | (uint32_t)p[4] << 24;
    *len = p[5];
    if (*len == 0 || *len > NX9_MAX_READ) { return 0; }
    return *addr >= NX9_FLASH_START && *addr <= NX9_FLASH_END - *len;
}
#endif
