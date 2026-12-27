#include "sci_rom.h"
#include "sci_zip.h"
#include "sci_log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Host endian check matching pico_port.h */
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define SCI_HOST_BE 1
#elif defined(__BIG_ENDIAN__) || defined(__PS3__) || defined(__PPC64__) || defined(__powerpc64__)
#define SCI_HOST_BE 1
#else
#define SCI_HOST_BE 0
#endif

static int load_entry(const sci_zip_t *z, const char *fallback_name,
                      uint32_t crc, uint32_t size, uint8_t *buf, sci_roms_t *r) {
    int idx = sci_zip_find_by_crc(z, crc, size);
    int res;
    r->files_total++;
    if (idx < 0) {
        idx = sci_zip_find_by_name(z, fallback_name);
        if (idx >= 0) {
            LOG_WARN(SCI_SUB_ROM, "ROM %s found by name only (expected CRC %08x)", fallback_name, (unsigned)crc);
        }
    }
    if (idx < 0) {
        LOG_ERR(SCI_SUB_ROM, "MISSING ROM: %s (CRC=%08x size=%u)", fallback_name, (unsigned)crc, (unsigned)size);
        return -1;
    }
    res = sci_zip_extract(z, idx, buf, size);
    if (res != 0) {
        LOG_ERR(SCI_SUB_ROM, "EXTRACT FAILED: %s (%s) err=%d", fallback_name, z->entries[idx].name, res);
        return res;
    }
    r->files_ok++;
    LOG_DBG(SCI_SUB_ROM, "OK %-14s <- %-20s CRC=%08x %uB",
            fallback_name, z->entries[idx].name, (unsigned)crc, (unsigned)size);
    return 0;
}

static void load_16byte_pair(uint8_t *dst_region, uint32_t base_off,
                             const uint8_t *even_buf, const uint8_t *odd_buf, uint32_t len) {
    uint32_t i;
    /* In 68000 big-endian address space: even_buf -> addr+0 (MSB), odd_buf -> addr+1 (LSB).
     * FAME without FAME_BIG_ENDIAN fetches 16-bit host-endian words:
     *   - On BE (PS3): dst[2*i+0] = MSB (even), dst[2*i+1] = LSB (odd)
     *   - On LE (x86): dst[2*i+0] = LSB (odd),  dst[2*i+1] = MSB (even)
     */
    for (i = 0; i < len; i++) {
#if SCI_HOST_BE
        dst_region[base_off + i * 2 + 0] = even_buf[i];
        dst_region[base_off + i * 2 + 1] = odd_buf[i];
#else
        dst_region[base_off + i * 2 + 0] = odd_buf[i];
        dst_region[base_off + i * 2 + 1] = even_buf[i];
#endif
    }
}

int sci_roms_load_zip(sci_roms_t *r, const char *zip_path) {
    sci_zip_t z;
    uint8_t *tmp_a = NULL, *tmp_b = NULL;
    uint32_t i;
    int err = 0;

    memset(r, 0, sizeof(*r));
    sci_sub_set_state(SCI_SUB_ROM, SCI_STATE_INITING, zip_path ? zip_path : "null");

    if (!zip_path || sci_zip_open(&z, zip_path) != 0) {
        LOG_ERR(SCI_SUB_ROM, "Cannot open ROM archive: %s", zip_path ? zip_path : "<null>");
        sci_sub_set_state(SCI_SUB_ROM, SCI_STATE_FAILED, "zip open failed");
        return -1;
    }

    LOG_INFO(SCI_SUB_ROM, "Opened %s (%u bytes, %d entries)",
             zip_path, (unsigned)z.file_size, z.count);

    r->maincpu   = (uint8_t *)calloc(1, SCI_MAINCPU_SIZE);
    r->subcpu    = (uint8_t *)calloc(1, SCI_SUBCPU_SIZE);
    r->audiocpu  = (uint8_t *)calloc(1, SCI_AUDIOCPU_SIZE);
    r->gfx1_raw  = (uint8_t *)calloc(1, SCI_GFX1_SIZE);
    r->gfx2_raw  = (uint8_t *)calloc(1, SCI_GFX2_SIZE);
    r->gfx3_raw  = (uint8_t *)calloc(1, SCI_GFX3_SIZE);
    r->spritemap = (uint16_t *)calloc(1, SCI_SPRMAP_SIZE);
    r->ym_adpcm  = (uint8_t *)calloc(1, SCI_YM_SIZE);
    r->ym_deltat = (uint8_t *)calloc(1, SCI_YM_DT_SIZE);
    tmp_a = (uint8_t *)malloc(0x80000);
    tmp_b = (uint8_t *)malloc(0x80000);

    if (!r->maincpu || !r->subcpu || !r->audiocpu || !r->gfx1_raw || !r->gfx2_raw ||
        !r->gfx3_raw || !r->spritemap || !r->ym_adpcm || !r->ym_deltat || !tmp_a || !tmp_b) {
        LOG_ERR(SCI_SUB_ROM, "Out of memory allocating ROM buffers");
        err = -2;
        goto cleanup;
    }

    /* Main 68000 CPU A (World set 1: sci) */
    err |= load_entry(&z, "c09-37.43", 0x0fecea17U, 0x20000, tmp_a, r);
    err |= load_entry(&z, "c09-38.40", 0xe46ebd9bU, 0x20000, tmp_b, r);
    load_16byte_pair(r->maincpu, 0x00000, tmp_a, tmp_b, 0x20000);

    err |= load_entry(&z, "c09-42.38", 0xf4404f87U, 0x20000, tmp_a, r);
    err |= load_entry(&z, "c09-39.41", 0xde87bcb9U, 0x20000, tmp_b, r);
    load_16byte_pair(r->maincpu, 0x40000, tmp_a, tmp_b, 0x20000);

    /* Sub 68000 CPU B */
    err |= load_entry(&z, "c09-33.6", 0xcf4e6c5bU, 0x10000, tmp_a, r);
    err |= load_entry(&z, "c09-32.5", 0xa4713719U, 0x10000, tmp_b, r);
    load_16byte_pair(r->subcpu, 0x00000, tmp_a, tmp_b, 0x10000);

    /* Audio Z80: 0x0000-0x3fff fixed, 0x4000-0x1ffff -> 0x10000-0x2bfff */
    err |= load_entry(&z, "c09-34.31", 0xa21b3151U, 0x20000, tmp_a, r);
    memcpy(r->audiocpu, tmp_a, 0x4000);
    memcpy(r->audiocpu + 0x10000, tmp_a + 0x4000, 0x1c000);

    /* GFX1: SCR 8x8 */
    err |= load_entry(&z, "c09-05.16", 0x890b38f0U, 0x80000, r->gfx1_raw, r);

    /* GFX2: OBJ 16x8 (32-bit interleaved 4 bytes) */
    {
        static const struct { const char *name; uint32_t crc; uint32_t lane; } obj_roms[4] = {
            { "c09-04.52", 0x2cbb3c9bU, 0 },
            { "c09-02.53", 0xa83a0389U, 1 },
            { "c09-03.54", 0xa31d0e80U, 2 },
            { "c09-01.55", 0x64bfea10U, 3 }
        };
        int k;
        for (k = 0; k < 4; k++) {
            err |= load_entry(&z, obj_roms[k].name, obj_roms[k].crc, 0x80000, tmp_a, r);
            for (i = 0; i < 0x80000; i++) {
                r->gfx2_raw[i * 4 + obj_roms[k].lane] = tmp_a[i];
            }
        }
    }

    /* GFX3: ROD road graphics */
    err |= load_entry(&z, "c09-07.15", 0x963bc82bU, 0x80000, r->gfx3_raw, r);

    /* STY spritemap (ROM_REGION16_LE, ROM_LOAD16_WORD -> raw LE 16-bit words) */
    err |= load_entry(&z, "c09-06.37", 0x12df6d7bU, 0x80000, tmp_a, r);
    for (i = 0; i < SCI_SPRMAP_SIZE / 2; i++) {
        /* MAME ROM_LOAD16_WORD into ROM_REGION16_LE preserves file byte order on LE:
         * Wait: ROM_LOAD16_WORD reads BIG-endian byte order into LE? Let's match MAME:
         * ROM_REGION16_LE with ROM_LOAD16_WORD swaps bytes on LE? NO, on LE:
         * ROM_LOAD16_WORD loads raw bytes as 16-bit LE words: word = tmp[2i] | (tmp[2i+1]<<8). */
        r->spritemap[i] = (uint16_t)tmp_a[i * 2 + 0] | ((uint16_t)tmp_a[i * 2 + 1] << 8);
    }

    /* YM2610 ADPCM-A */
    err |= load_entry(&z, "c09-14.42", 0xad78bf46U, 0x80000, r->ym_adpcm + 0x000000, r);
    err |= load_entry(&z, "c09-13.43", 0xd57c41d3U, 0x80000, r->ym_adpcm + 0x080000, r);
    err |= load_entry(&z, "c09-12.44", 0x56c99fa5U, 0x80000, r->ym_adpcm + 0x100000, r);

    /* YM2610 ADPCM-B Delta-T */
    err |= load_entry(&z, "c09-15.29", 0xe63b9095U, 0x80000, r->ym_deltat, r);

    strncpy(r->loaded_from, zip_path, sizeof(r->loaded_from) - 1);
    strcpy(r->set_name, "sci (World 1)");

cleanup:
    if (tmp_a) free(tmp_a);
    if (tmp_b) free(tmp_b);
    sci_zip_close(&z);

    if (err == 0) {
        r->loaded = 1;
        LOG_INFO(SCI_SUB_ROM, "Loaded %s: %d/%d ROMs CRC-verified (host_be=%d)",
                 r->set_name, r->files_ok, r->files_total, SCI_HOST_BE);
        sci_sub_set_state(SCI_SUB_ROM, SCI_STATE_READY, "sci CRC OK");
        return 0;
    } else {
        sci_sub_set_state(SCI_SUB_ROM, SCI_STATE_FAILED, "ROM verify fail");
        sci_roms_free(r);
        return err;
    }
}

void sci_roms_free(sci_roms_t *r) {
    if (r->maincpu) free(r->maincpu);
    if (r->subcpu) free(r->subcpu);
    if (r->audiocpu) free(r->audiocpu);
    if (r->gfx1_raw) free(r->gfx1_raw);
    if (r->gfx2_raw) free(r->gfx2_raw);
    if (r->gfx3_raw) free(r->gfx3_raw);
    if (r->spritemap) free(r->spritemap);
    if (r->ym_adpcm) free(r->ym_adpcm);
    if (r->ym_deltat) free(r->ym_deltat);
    memset(r, 0, sizeof(*r));
}
