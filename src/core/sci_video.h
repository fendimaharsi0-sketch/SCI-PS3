#ifndef SCI_VIDEO_H
#define SCI_VIDEO_H

#include <stdint.h>
#include "sci_rom.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SCI_SCREEN_W      320
#define SCI_WIDE_W        426  /* True 16:9 POV (320 + 2*53, aspect 1.775) */
#define SCI_MAX_W         432  /* 16px / 64-byte aligned stride (432*4=1728) */
#define SCI_WIDE_PAD      ((SCI_WIDE_W - SCI_SCREEN_W) / 2)
#define SCI_SCREEN_H      256
#define SCI_VIS_MIN_Y     16   /* 2*8 */
#define SCI_VIS_MAX_Y     255  /* 32*8-1 */
#define SCI_VIS_H         240

#define SCI_PAL_ENTRIES   4096
#define SCI_TC0100_BYTES  0x10000
#define SCI_TC0150_BYTES  0x2000
#define SCI_SPRRAM_BYTES  0x4000

typedef struct {
    /* Decoded graphics (1 byte per 4bpp pixel, value 0..15) */
    uint8_t  *obj_gfx;    /* 16x8 sprite chunks */
    uint32_t  obj_count;
    uint8_t  *scr_gfx;    /* 8x8 background/foreground tiles */
    uint32_t  scr_count;
    uint8_t   tx_gfx[256 * 8 * 8]; /* dynamic 8x8 2bpp text tiles from TC0100SCN RAM */
    uint8_t   tx_dirty[256];

    const uint16_t *road_gfx;
    const uint16_t *spritemap;

    /* Video RAM (host-endian uint16_t) */
    uint16_t  pal_ram[SCI_PAL_ENTRIES];
    uint32_t  pal_argb[SCI_PAL_ENTRIES]; /* 0xFFRRGGBB */
    uint16_t  scn_ram[SCI_TC0100_BYTES / 2];
    uint16_t  scn_ctrl[8];
    uint16_t  rod_ram[SCI_TC0150_BYTES / 2];
    uint16_t  spr_ram[SCI_SPRRAM_BYTES / 2];
    uint8_t   sci_spriteframe;

    /* Intermediate indexed16 + priority buffers (stride = 320 or 426) */
    uint16_t  fb_idx[SCI_MAX_W * SCI_SCREEN_H];
    uint8_t   prio[SCI_MAX_W * SCI_SCREEN_H];

    /* Final ARGB32 visible framebuffer (320x240 or 426x240 packed) */
    uint32_t  fb_argb[SCI_MAX_W * SCI_VIS_H];
    uint8_t   widescreen;

    /* Stats for diagnostics */
    uint32_t  sprites_drawn;
    uint32_t  road_lines_drawn;
    uint32_t  bad_sprite_chunks;
    uint32_t  pal_writes;
    uint32_t  scn_writes;
    uint32_t  rod_writes;
    uint32_t  spr_writes;
    uint8_t   layer_disable;
    uint8_t   dblwidth;
    uint8_t   flipscreen;
    uint8_t   bottomlayer;
} sci_video_t;

int  sci_video_init(sci_video_t *v, const sci_roms_t *roms);
void sci_video_free(sci_video_t *v);
void sci_video_reset(sci_video_t *v);
void sci_video_postload(sci_video_t *v);

/* Palette (0x800000-0x801fff, xBBBBBGGGGGRRRRR) */
uint16_t sci_pal_r(sci_video_t *v, uint32_t word_off);
void     sci_pal_w(sci_video_t *v, uint32_t word_off, uint16_t data, uint16_t mask);

/* TC0100SCN (0xa00000-0xa0ffff, ctrl 0xa20000-0xa2000f) */
uint16_t sci_scn_r(sci_video_t *v, uint32_t word_off);
void     sci_scn_w(sci_video_t *v, uint32_t word_off, uint16_t data, uint16_t mask);
uint16_t sci_scn_ctrl_r(sci_video_t *v, uint32_t word_off);
void     sci_scn_ctrl_w(sci_video_t *v, uint32_t word_off, uint16_t data, uint16_t mask);

/* TC0150ROD (CPU B 0xa00000-0xa01fff) */
uint16_t sci_rod_r(sci_video_t *v, uint32_t word_off);
void     sci_rod_w(sci_video_t *v, uint32_t word_off, uint16_t data, uint16_t mask);

/* Sprite RAM & spriteframe (CPU A 0xc00000-0xc03fff, 0xc08000) */
uint16_t sci_spr_r(sci_video_t *v, uint32_t word_off);
void     sci_spr_w(sci_video_t *v, uint32_t word_off, uint16_t data, uint16_t mask);
uint16_t sci_spriteframe_r(sci_video_t *v);
void     sci_spriteframe_w(sci_video_t *v, uint16_t data);

/* Render full frame into v->fb_argb (320x240 or 426x240 when widescreen=1) */
static inline int sci_video_width(const sci_video_t *v) {
    return v->widescreen ? SCI_WIDE_W : SCI_SCREEN_W;
}
void sci_video_render(sci_video_t *v);

#ifdef __cplusplus
}
#endif

#endif /* SCI_VIDEO_H */
