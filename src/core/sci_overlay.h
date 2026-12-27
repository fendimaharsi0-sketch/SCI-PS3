#ifndef SCI_OVERLAY_H
#define SCI_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float    fps;
    float    frame_ms;
    uint32_t frame_num;
    uint32_t pc_a;
    uint32_t pc_b;
    uint16_t pc_z;
    uint32_t mem_kb;
    uint32_t audio_samples;
    uint32_t sprites;
    uint32_t road_lines;
    uint32_t pal_writes;
    uint32_t scn_writes;
    uint32_t rod_writes;
    uint32_t spr_writes;
    uint8_t  spriteframe;
    uint8_t  steer;
    uint8_t  in0;
    uint8_t  in1;
    const char *renderer_name;
    const char *resolution_str;
    const char *rom_name;
} sci_diag_info_t;

void sci_overlay_draw_text(uint32_t *fb, int fb_w, int fb_h, int x, int y,
                           const char *text, uint32_t fg, uint32_t bg, int use_bg);
void sci_overlay_draw_rect(uint32_t *fb, int fb_w, int fb_h, int x, int y,
                           int w, int h, uint32_t argb, int blend);
void sci_overlay_render(uint32_t *fb, int fb_w, int fb_h, const sci_diag_info_t *d, int page);

#ifdef __cplusplus
}
#endif

#endif /* SCI_OVERLAY_H */
