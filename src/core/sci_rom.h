#ifndef SCI_ROM_H
#define SCI_ROM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCI_MAINCPU_SIZE   0x80000  /* 512 KB */
#define SCI_SUBCPU_SIZE    0x20000  /* 128 KB */
#define SCI_AUDIOCPU_SIZE  0x2c000  /* 176 KB (0x4000 fixed + 0x1c000 banked at 0x10000) */
#define SCI_GFX1_SIZE      0x80000  /* 512 KB SCR 8x8 */
#define SCI_GFX2_SIZE      0x200000 /* 2 MB OBJ 16x8 */
#define SCI_GFX3_SIZE      0x80000  /* 512 KB ROD road lines */
#define SCI_SPRMAP_SIZE    0x80000  /* 512 KB STY spritemap (16-bit LE words) */
#define SCI_YM_SIZE        0x180000 /* 1.5 MB ADPCM-A */
#define SCI_YM_DT_SIZE     0x80000  /* 512 KB ADPCM-B Delta-T */

typedef struct {
    uint8_t  *maincpu;     /* host-endian 16-bit word array for FAME */
    uint8_t  *subcpu;      /* host-endian 16-bit word array for FAME */
    uint8_t  *audiocpu;    /* raw bytes for Z80 */
    uint8_t  *gfx1_raw;    /* SCR 8x8 raw bytes */
    uint8_t  *gfx2_raw;    /* OBJ 16x8 interleaved 32-bit raw bytes */
    uint8_t  *gfx3_raw;    /* ROD road gfx raw bytes */
    uint16_t *spritemap;   /* STY spritemap decoded as host-endian uint16_t */
    uint8_t  *ym_adpcm;    /* ADPCM-A */
    uint8_t  *ym_deltat;   /* ADPCM-B */
    char      loaded_from[256];
    char      set_name[16];
    int       loaded;
    int       files_ok;
    int       files_total;
} sci_roms_t;

/* Loads S.C.I. ROM set from a zip path (or tries default locations if path==NULL). */
int sci_roms_load_zip(sci_roms_t *r, const char *zip_path);
void sci_roms_free(sci_roms_t *r);

#ifdef __cplusplus
}
#endif

#endif /* SCI_ROM_H */
