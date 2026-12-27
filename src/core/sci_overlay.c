#include "sci_overlay.h"
#include "sci_font.h"
#include "sci_log.h"
#include <stdio.h>
#include <string.h>

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src) {
    uint32_t a = (src >> 24) & 0xff;
    uint32_t inv = 255 - a;
    uint32_t r = (((src >> 16) & 0xff) * a + ((dst >> 16) & 0xff) * inv) >> 8;
    uint32_t g = (((src >> 8) & 0xff) * a + ((dst >> 8) & 0xff) * inv) >> 8;
    uint32_t b = ((src & 0xff) * a + (dst & 0xff) * inv) >> 8;
    return 0xFF000000U | (r << 16) | (g << 8) | b;
}

void sci_overlay_draw_rect(uint32_t *fb, int fb_w, int fb_h, int x, int y,
                           int w, int h, uint32_t argb, int blend) {
    int yy, xx;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > fb_w ? fb_w : x + w;
    int y1 = y + h > fb_h ? fb_h : y + h;
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = fb + yy * fb_w;
        for (xx = x0; xx < x1; xx++) {
            row[xx] = blend ? blend_pixel(row[xx], argb) : argb;
        }
    }
}

void sci_overlay_draw_text(uint32_t *fb, int fb_w, int fb_h, int x, int y,
                           const char *text, uint32_t fg, uint32_t bg, int use_bg) {
    int cx = x;
    while (*text) {
        unsigned char c = (unsigned char)*text++;
        if (c == '\n') {
            cx = x;
            y += 8;
            continue;
        }
        if (c < 0x20 || c > 0x7e) c = '?';
        {
            const uint8_t *glyph = g_sci_font8x8[c - 0x20];
            int row, col;
            for (row = 0; row < 8; row++) {
                int py = y + row;
                if (py < 0 || py >= fb_h) continue;
                uint8_t bits = glyph[row];
                for (col = 0; col < 8; col++) {
                    int px = cx + col;
                    if (px < 0 || px >= fb_w) continue;
                    if (bits & (0x80 >> col)) {
                        fb[py * fb_w + px] = fg;
                    } else if (use_bg) {
                        fb[py * fb_w + px] = blend_pixel(fb[py * fb_w + px], bg);
                    }
                }
            }
        }
        cx += 8;
        if (cx + 8 > fb_w) break;
    }
}

static uint32_t state_color(sci_sub_state_t st) {
    switch (st) {
        case SCI_STATE_RUNNING:  return 0xFF44FF66U;
        case SCI_STATE_READY:    return 0xFF66CCFFU;
        case SCI_STATE_INITING:  return 0xFFFFFF44U;
        case SCI_STATE_DEGRADED: return 0xFFFFAA22U;
        case SCI_STATE_FAILED:   return 0xFFFF4444U;
        default:                 return 0xFFAAAAAAU;
    }
}

void sci_overlay_render(uint32_t *fb, int fb_w, int fb_h, const sci_diag_info_t *d, int page) {
    char buf[80];
    uint32_t errs = 0, warns = 0;
    int y = 6;
    int i;

    sci_log_get_counts(&errs, &warns);
    sci_overlay_draw_rect(fb, fb_w, fb_h, 2, 2, fb_w - 4, 152, 0xC8000814U, 1);
    sci_overlay_draw_rect(fb, fb_w, fb_h, 2, 2, fb_w - 4, 1, 0xFF33AAFFU, 0);
    sci_overlay_draw_rect(fb, fb_w, fb_h, 2, 153, fb_w - 4, 1, 0xFF33AAFFU, 0);

    snprintf(buf, sizeof(buf), "SCI-PS3 DIAG [%s]  F:%u  ERR:%u WRN:%u",
             page == 0 ? "PERF" : "LOG", (unsigned)d->frame_num, (unsigned)errs, (unsigned)warns);
    sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, buf, 0xFF55DDFFU, 0, 0);
    y += 10;

    if (page == 0) {
        snprintf(buf, sizeof(buf), "FPS:%.1f (%.2fms)  %s  %s",
                 d->fps, d->frame_ms, d->resolution_str ? d->resolution_str : "?",
                 d->renderer_name ? d->renderer_name : "?");
        sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, buf, 0xFFFFFFFFU, 0, 0); y += 9;

        snprintf(buf, sizeof(buf), "ROM:%s  MEM:%uKB  AUD:%u",
                 d->rom_name ? d->rom_name : "none", (unsigned)d->mem_kb, (unsigned)d->audio_samples);
        sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, buf, 0xFFCCCCCCU, 0, 0); y += 9;

        snprintf(buf, sizeof(buf), "68KA:%06X 68KB:%06X Z80:%04X SF:%02X",
                 (unsigned)d->pc_a, (unsigned)d->pc_b, (unsigned)d->pc_z, d->spriteframe);
        sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, buf, 0xFFFFEE77U, 0, 0); y += 9;

        snprintf(buf, sizeof(buf), "SPR:%u ROD:%u ST:%02X IN0:%02X IN1:%02X",
                 (unsigned)d->sprites, (unsigned)d->road_lines, d->steer, d->in0, d->in1);
        sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, buf, 0xFFCCCCCCU, 0, 0); y += 9;

        snprintf(buf, sizeof(buf), "WR P:%u S:%u R:%u O:%u",
                 (unsigned)d->pal_writes, (unsigned)d->scn_writes,
                 (unsigned)d->rod_writes, (unsigned)d->spr_writes);
        sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, buf, 0xFF99CCFFU, 0, 0); y += 11;

        for (i = 0; i < SCI_SUB_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            sci_sub_state_t st = sci_sub_get_state((sci_subsystem_t)i);
            snprintf(buf, sizeof(buf), "%-6s:%-8s",
                     sci_sub_name((sci_subsystem_t)i), sci_sub_state_name(st));
            sci_overlay_draw_text(fb, fb_w, fb_h, 6 + col * 154, y + row * 9,
                                  buf, state_color(st), 0, 0);
        }
    } else {
        const char *lines[14];
        int n = sci_log_get_recent(lines, 14);
        for (i = 0; i < n; i++) {
            char clipped[39];
            uint32_t col = 0xFFDDDDDDU;
            const char *s = lines[i];
            const char *tag = strstr(s, "ERR");
            if (tag) col = 0xFFFF5555U;
            else if (strstr(s, "WRN")) col = 0xFFFFBB44U;
            /* Skip prefix "[00001 F00001 " to fit 38 chars */
            if (strlen(s) > 15) s += 15;
            strncpy(clipped, s, 38);
            clipped[38] = '\0';
            sci_overlay_draw_text(fb, fb_w, fb_h, 6, y, clipped, col, 0, 0);
            y += 9;
        }
    }
}
