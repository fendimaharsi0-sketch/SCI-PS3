/*
 * Headless host verifier for S.C.I. (Special Criminal Investigation).
 * Loads sci.zip, runs real frames, checks palette/VRAM/road/sprites/audio activity,
 * and saves BMP screenshots + persistent log for direct visual verification.
 */
#include "../core/sci_log.h"
#include "../core/sci_rom.h"
#include "../core/sci_machine.h"
#include "../core/sci_overlay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int save_bmp(const char *path, const uint32_t *argb, int w, int h) {
    FILE *fp = fopen(path, "wb");
    uint8_t hdr[54];
    uint32_t data_sz = (uint32_t)(w * h * 3);
    uint32_t file_sz = 54 + data_sz;
    int y, x;
    if (!fp) return -1;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = file_sz & 0xff; hdr[3] = (file_sz >> 8) & 0xff;
    hdr[4] = (file_sz >> 16) & 0xff; hdr[5] = (file_sz >> 24) & 0xff;
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = w & 0xff; hdr[19] = (w >> 8) & 0xff;
    hdr[22] = h & 0xff; hdr[23] = (h >> 8) & 0xff;
    hdr[26] = 1;
    hdr[28] = 24;
    fwrite(hdr, 1, 54, fp);
    for (y = h - 1; y >= 0; y--) {
        for (x = 0; x < w; x++) {
            uint32_t p = argb[y * w + x];
            uint8_t bgr[3] = { (uint8_t)(p & 0xff), (uint8_t)((p >> 8) & 0xff), (uint8_t)((p >> 16) & 0xff) };
            fwrite(bgr, 1, 3, fp);
        }
    }
    fclose(fp);
    return 0;
}

static uint32_t count_nonblack(const uint32_t *fb, int n) {
    int i; uint32_t c = 0;
    for (i = 0; i < n; i++) if ((fb[i] & 0x00ffffffU) != 0) c++;
    return c;
}

int main(int argc, char **argv) {
    const char *zip_path = argc > 1 ? argv[1] : "sci.zip";
    int frames = argc > 2 ? atoi(argv[2]) : 900;
    sci_roms_t roms;
    int16_t audio[SCI_FRAME_SAMPLES * 2];
    int f;
    clock_t t0, t1;
    uint32_t audio_nonzero = 0;

    sci_log_init("sci_host_verify.log", SCI_LOG_INFO);
    LOG_INFO(SCI_SUB_LOG, "Headless host verification: zip=%s frames=%d", zip_path, frames);

    if (sci_roms_load_zip(&roms, zip_path) != 0) {
        LOG_ERR(SCI_SUB_ROM, "Verification aborted: ROM load failed");
        sci_log_shutdown();
        return 1;
    }

    if (sci_machine_init(&roms) != 0) {
        LOG_ERR(SCI_SUB_CPU_A, "Verification aborted: machine init failed");
        sci_roms_free(&roms);
        sci_log_shutdown();
        return 2;
    }

    t0 = clock();
    for (f = 1; f <= frames; f++) {
        int do_render = (f == 500 || f == 900 || f == 1200 || f == 1500 || f == 1800 || f == frames);
        int16_t max_amp = 0;
        int i;

        /* Press coin + start during test window if running >= 900 frames */
        sci_input_t in;
        sci_machine_get_input(&in);
        in.in0 = 0xff;
        in.in1 = 0xef;
        if (f >= 680 && f <= 690) in.in0 &= (uint8_t)~0x04; /* COIN1 */
        if (f >= 920 && f <= 935) in.in1 &= (uint8_t)~0x08; /* START1 */
        if (f >= 1000) in.in1 &= (uint8_t)~0x20;            /* ACCEL */
        if (f >= 1300 && f <= 1500) in.steer = 0xb0;        /* gentle right steer */
        sci_machine_set_input(&in);

        sci_machine_run_frame(do_render, audio, SCI_FRAME_SAMPLES);
        for (i = 0; i < SCI_FRAME_SAMPLES * 2; i++) {
            int16_t a = audio[i] < 0 ? -audio[i] : audio[i];
            if (a > max_amp) max_amp = a;
        }
        if (max_amp > 32) audio_nonzero++;

        if (do_render) {
            const sci_video_t *v = sci_machine_get_video();
            uint32_t nb = count_nonblack(v->fb_argb, SCI_SCREEN_W * SCI_VIS_H);
            char name[64];
            snprintf(name, sizeof(name), "verify_f%04d.bmp", f);
            save_bmp(name, v->fb_argb, SCI_SCREEN_W, SCI_VIS_H);
            {
                int ty0 = (-(int16_t)v->scn_ctrl[3] - 8 + 40) & 511;
                int ti0 = (ty0 >> 3) * 64 + 20;
                uint16_t a0 = v->scn_ram[ti0 * 2];
                uint16_t c0 = v->scn_ram[ti0 * 2 + 1];
                int px_idx = v->fb_idx[40 * SCI_SCREEN_W + 160];
                int p0_col = (a0 & 0xff) << 4;
                LOG_INFO(SCI_SUB_VIDEO,
                         "F%04d SKY ty=%d ti=%04x attr=%04x code=%04x fb=%03x argb=%08x pal=%08x/%08x rs=%04x cs=%04x g1=%02x%02x",
                         f, ty0, ti0, a0, c0, px_idx, v->fb_argb[24 * SCI_SCREEN_W + 160],
                         v->pal_argb[p0_col & 0xfff], v->pal_argb[(p0_col + 1) & 0xfff],
                         v->scn_ram[0x6000 + ((40 - 8) & 0xff)],
                         v->scn_ram[0x7000 + 20],
                         v->scr_gfx && c0 < v->scr_count ? v->scr_gfx[c0 * 64 + 0] : 0xff,
                         v->scr_gfx && c0 < v->scr_count ? v->scr_gfx[c0 * 64 + 1] : 0xff);
            }

            if (f == frames) {
                uint32_t fb_ov[SCI_SCREEN_W * SCI_VIS_H];
                sci_diag_info_t d;
                memset(&d, 0, sizeof(d));
                d.fps = 60.0f; d.frame_ms = 16.6f; d.frame_num = (uint32_t)f;
                d.pc_a = sci_machine_get_pc_a(); d.pc_b = sci_machine_get_pc_b(); d.pc_z = sci_machine_get_pc_z();
                d.mem_kb = sci_machine_get_mem_kb(); d.audio_samples = sci_machine_get_audio_total();
                d.sprites = v->sprites_drawn; d.road_lines = v->road_lines_drawn;
                d.pal_writes = v->pal_writes; d.scn_writes = v->scn_writes;
                d.rod_writes = v->rod_writes; d.spr_writes = v->spr_writes;
                d.spriteframe = v->sci_spriteframe; d.steer = in.steer; d.in0 = in.in0; d.in1 = in.in1;
                d.renderer_name = "HOST-BMP"; d.resolution_str = "320x240"; d.rom_name = roms.set_name;
                memcpy(fb_ov, v->fb_argb, sizeof(fb_ov));
                sci_overlay_render(fb_ov, SCI_SCREEN_W, SCI_VIS_H, &d, 0);
                save_bmp("verify_overlay.bmp", fb_ov, SCI_SCREEN_W, SCI_VIS_H);
            }
        }
    }
    t1 = clock();
    {
        double elapsed = (double)(t1 - t0) / (double)CLOCKS_PER_SEC;
        LOG_INFO(SCI_SUB_LOG, "Done %d frames in %.2fs (%.1f FPS host) | audio_active_frames=%u",
                 frames, elapsed, elapsed > 0 ? frames / elapsed : 0.0, (unsigned)audio_nonzero);
    }

    sci_machine_shutdown();
    sci_roms_free(&roms);
    sci_log_shutdown();
    return 0;
}
