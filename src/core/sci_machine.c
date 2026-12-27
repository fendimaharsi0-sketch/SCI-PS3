/*
 * S.C.I. (Special Criminal Investigation, Taito Z) Machine Core
 *
 * Hardware:
 *   - Main CPU A: M68000 @ 12 MHz (FAME core)
 *   - Sub  CPU B: M68000 @ 12 MHz (FAME core)
 *   - Audio CPU:  Z80    @  4 MHz (CZ80 core)
 *   - Sound:      YM2610 @  8 MHz (FM + ADPCM-A/B via fm.c/ymdeltat.c + SSG)
 *   - Comm:       TC0140SYT
 *   - I/O:        TC0220IOC + analog/digital steering
 *   - Video:      TC0100SCN + TC0150ROD + dual-page 16x8 sprite generator
 */
#include "sci_machine.h"
#include "sci_log.h"
#include "../cpu/fame/fame.h"
#include "../cpu/cz80/cz80.h"
#include "../sound/sndintrf.h"
#include "../sound/fm.h"
#include "../sound/taitosnd.h"
#include "../sound/ym2610_ssg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Stubs required by PicoDrive's famec.c idle-loop detector (unused in SCI) */
M68K_CONTEXT PicoCpuFS68k;
int SekIsIdleReady(void) { return 0; }
int SekIsIdleCode(unsigned short *dst, int bytes) { (void)dst; (void)bytes; return 0; }
void SekRegisterIdlePatch(unsigned int pc, int oldop, void *ctx) { (void)pc; (void)oldop; (void)ctx; }
void SekFinishIdleDet(void) {}

/* Cycles per 60 Hz frame */
#define M68K_CYCLES_PER_FRAME   200000
#define Z80_CYCLES_PER_FRAME    66667
#define INTERLEAVE_SLICES       50
#define M68K_SLICE              (M68K_CYCLES_PER_FRAME / INTERLEAVE_SLICES) /* 4000 */
#define Z80_SLICE               (Z80_CYCLES_PER_FRAME  / INTERLEAVE_SLICES) /* 1333 */

#define YM_CLOCK                8000000
#define YM_NATIVE_RATE          (YM_CLOCK / 72) /* 111111 Hz -> resampled to 48000 */

/* RAM buffers (host-endian uint16_t words for 68K) */
static uint16_t g_ram_a0[0x8000 / 2];      /* 0x100000-0x107fff */
static uint16_t g_ram_shared[0x4000 / 2];  /* A:0x108000 B:0x208000 */
static uint16_t g_ram_a1[0x4000 / 2];      /* 0x10c000-0x10ffff */
static uint16_t g_ram_b[0x4000 / 2];       /* 0x200000-0x203fff */
static uint8_t  g_ram_z80[0x2000];         /* 0xc000-0xdfff */

static const sci_roms_t *g_roms = NULL;
static uint16_t *g_rom_a = NULL;
static uint16_t *g_rom_b = NULL;

static M68K_CONTEXT g_cpu_a;
static M68K_CONTEXT g_cpu_b;
static cz80_struc   g_cpu_z;

static sci_video_t  g_video;
static sci_input_t  g_input;
static uint8_t      g_tc0220_regs[8];

static int          g_sound_bank = 0;
static int          g_z80_reset = 0;
static int          g_sci_int6 = 0;
static uint32_t     g_frame = 0;
static uint32_t     g_audio_total = 0;

/* YM2610 + SSG + Timers */
static void        *g_ym = NULL;
static ssg_state_t  g_ssg;
static uint8_t      g_pan[4] = { 255, 255, 255, 255 };
static int          g_ym_timer_en[2] = { 0, 0 };
static double       g_ym_timer_rem[2] = { 0.0, 0.0 };
static double       g_ym_timer_period[2] = { 0.0, 0.0 };

/* Audio scratch buffers for YM2610 update (48 kHz direct output or resampled) */
static int16_t      g_ym_buf_l[SCI_FRAME_SAMPLES + 64];
static int16_t      g_ym_buf_r[SCI_FRAME_SAMPLES + 64];

static const ssg_callbacks g_ssg_cb = {
    ssg_set_clock,
    ssg_write,
    ssg_read,
    ssg_reset
};

/* Required callback referenced by fm.c */
void ym2610_update_request(void *param) {
    (void)param;
}

static void ym_timer_handler(void *param, int c, int count, int clock) {
    (void)param;
    if (c < 0 || c > 1) return;
    if (count == 0) {
        g_ym_timer_en[c] = 0;
    } else {
        /* Period in Z80 cycles (Z80 runs at 4 MHz) */
        double sec = (double)count / (double)clock;
        double z80_cyc = sec * 4000000.0;
        g_ym_timer_period[c] = z80_cyc;
        if (!g_ym_timer_en[c]) {
            g_ym_timer_rem[c] = z80_cyc;
            g_ym_timer_en[c] = 1;
        }
    }
}

static void ym_irq_handler(void *param, int irq) {
    (void)param;
    Cz80_Set_IRQ(&g_cpu_z, 0, irq ? ASSERT_LINE : CLEAR_LINE);
}

static void syt_nmi_cb(void) {
    Cz80_Set_IRQ(&g_cpu_z, IRQ_LINE_NMI, PULSE_LINE);
}

static void syt_reset_cb(int asserted) {
    g_z80_reset = asserted;
    if (!asserted) {
        Cz80_Reset(&g_cpu_z);
    }
}

/* ---- TC0220IOC & Steering ---- */

static uint8_t tc0220_read(uint32_t off) {
    switch (off & 7) {
        case 0: return g_input.dswa;
        case 1: return g_input.dswb;
        case 2: return g_input.in0;
        case 3: return g_input.in1;
        case 4: return g_tc0220_regs[4];
        case 7: return 0xff;
        default: return 0xff;
    }
}

static void tc0220_write(uint32_t off, uint8_t data) {
    g_tc0220_regs[off & 7] = data;
}

static uint16_t sci_steer_read(uint32_t word_off) {
    int steer = (((int)g_input.steer - 0x80) * 0xc0) / 0x100;
    uint16_t us = (uint16_t)(steer & 0xffff);
    switch (word_off & 7) {
        case 4: return us & 0xff;
        case 5: return (us >> 8) & 0xff;
        default: return 0xff;
    }
}

/* ---- 68000 CPU A memory map ---- */

static unsigned int cpua_read_word(unsigned int a) {
    a &= 0xffffff;
    if (a < 0x080000) return g_rom_a[a >> 1];
    if (a >= 0x100000 && a < 0x108000) return g_ram_a0[(a - 0x100000) >> 1];
    if (a >= 0x108000 && a < 0x10c000) return g_ram_shared[(a - 0x108000) >> 1];
    if (a >= 0x10c000 && a < 0x110000) return g_ram_a1[(a - 0x10c000) >> 1];
    if (a >= 0x200000 && a < 0x200010) return tc0220_read((a >> 1) & 7);
    if (a >= 0x200010 && a < 0x200020) return sci_steer_read((a >> 1) & 7);
    if (a >= 0x420000 && a < 0x420004) return (a & 2) ? tc0140syt_comm_r() : 0;
    if (a >= 0x800000 && a < 0x802000) return sci_pal_r(&g_video, (a - 0x800000) >> 1);
    if (a >= 0xa00000 && a < 0xa10000) return sci_scn_r(&g_video, (a - 0xa00000) >> 1);
    if (a >= 0xa20000 && a < 0xa20010) return sci_scn_ctrl_r(&g_video, (a - 0xa20000) >> 1);
    if (a >= 0xc00000 && a < 0xc04000) return sci_spr_r(&g_video, (a - 0xc00000) >> 1);
    if (a >= 0xc08000 && a < 0xc08002) return sci_spriteframe_r(&g_video);
    return 0;
}

static unsigned int cpua_read_byte(unsigned int a) {
    uint16_t w = (uint16_t)cpua_read_word(a & ~1U);
    return (a & 1) ? (w & 0xff) : (w >> 8);
}

static unsigned int cpua_read_long(unsigned int a) {
    return (cpua_read_word(a) << 16) | cpua_read_word(a + 2);
}

static void cpua_write_word_masked(unsigned int a, uint16_t d, uint16_t mask) {
    a &= 0xffffff;
    if (a >= 0x100000 && a < 0x108000) {
        uint32_t i = (a - 0x100000) >> 1;
        g_ram_a0[i] = (uint16_t)((g_ram_a0[i] & ~mask) | (d & mask));
        return;
    }
    if (a >= 0x108000 && a < 0x10c000) {
        uint32_t i = (a - 0x108000) >> 1;
        g_ram_shared[i] = (uint16_t)((g_ram_shared[i] & ~mask) | (d & mask));
        return;
    }
    if (a >= 0x10c000 && a < 0x110000) {
        uint32_t i = (a - 0x10c000) >> 1;
        g_ram_a1[i] = (uint16_t)((g_ram_a1[i] & ~mask) | (d & mask));
        return;
    }
    if (a >= 0x200000 && a < 0x200010) {
        if (mask & 0x00ff) tc0220_write((a >> 1) & 7, (uint8_t)(d & 0xff));
        return;
    }
    if (a >= 0x420000 && a < 0x420004) {
        if ((a & 2) == 0) tc0140syt_port_w((uint8_t)(d & 0xff));
        else tc0140syt_comm_w((uint8_t)(d & 0xff));
        return;
    }
    if (a >= 0x800000 && a < 0x802000) {
        sci_pal_w(&g_video, (a - 0x800000) >> 1, d, mask);
        return;
    }
    if (a >= 0xa00000 && a < 0xa10000) {
        sci_scn_w(&g_video, (a - 0xa00000) >> 1, d, mask);
        return;
    }
    if (a >= 0xa20000 && a < 0xa20010) {
        sci_scn_ctrl_w(&g_video, (a - 0xa20000) >> 1, d, mask);
        return;
    }
    if (a >= 0xc00000 && a < 0xc04000) {
        sci_spr_w(&g_video, (a - 0xc00000) >> 1, d, mask);
        return;
    }
    if (a >= 0xc08000 && a < 0xc08002) {
        sci_spriteframe_w(&g_video, d);
        return;
    }
}

static void cpua_write_word(unsigned int a, unsigned short d) {
    cpua_write_word_masked(a, d, 0xffff);
}

static void cpua_write_byte(unsigned int a, unsigned char d) {
    if (a & 1) cpua_write_word_masked(a & ~1U, (uint16_t)d, 0x00ff);
    else       cpua_write_word_masked(a & ~1U, (uint16_t)(d << 8), 0xff00);
}

static void cpua_write_long(unsigned int a, unsigned int d) {
    cpua_write_word(a, (unsigned short)(d >> 16));
    cpua_write_word(a + 2, (unsigned short)(d & 0xffff));
}

/* ---- 68000 CPU B memory map ---- */

static unsigned int cpub_read_word(unsigned int a) {
    a &= 0xffffff;
    if (a < 0x020000) return g_rom_b[a >> 1];
    if (a >= 0x200000 && a < 0x204000) return g_ram_b[(a - 0x200000) >> 1];
    if (a >= 0x208000 && a < 0x20c000) return g_ram_shared[(a - 0x208000) >> 1];
    if (a >= 0xa00000 && a < 0xa02000) return sci_rod_r(&g_video, (a - 0xa00000) >> 1);
    return 0;
}

static unsigned int cpub_read_byte(unsigned int a) {
    uint16_t w = (uint16_t)cpub_read_word(a & ~1U);
    return (a & 1) ? (w & 0xff) : (w >> 8);
}

static unsigned int cpub_read_long(unsigned int a) {
    return (cpub_read_word(a) << 16) | cpub_read_word(a + 2);
}

static void cpub_write_word_masked(unsigned int a, uint16_t d, uint16_t mask) {
    a &= 0xffffff;
    if (a >= 0x200000 && a < 0x204000) {
        uint32_t i = (a - 0x200000) >> 1;
        g_ram_b[i] = (uint16_t)((g_ram_b[i] & ~mask) | (d & mask));
        return;
    }
    if (a >= 0x208000 && a < 0x20c000) {
        uint32_t i = (a - 0x208000) >> 1;
        g_ram_shared[i] = (uint16_t)((g_ram_shared[i] & ~mask) | (d & mask));
        return;
    }
    if (a >= 0xa00000 && a < 0xa02000) {
        sci_rod_w(&g_video, (a - 0xa00000) >> 1, d, mask);
        return;
    }
}

static void cpub_write_word(unsigned int a, unsigned short d) {
    cpub_write_word_masked(a, d, 0xffff);
}

static void cpub_write_byte(unsigned int a, unsigned char d) {
    if (a & 1) cpub_write_word_masked(a & ~1U, (uint16_t)d, 0x00ff);
    else       cpub_write_word_masked(a & ~1U, (uint16_t)(d << 8), 0xff00);
}

static void cpub_write_long(unsigned int a, unsigned int d) {
    cpub_write_word(a, (unsigned short)(d >> 16));
    cpub_write_word(a + 2, (unsigned short)(d & 0xffff));
}

static void cpu_a_iack(unsigned level) {
    if (g_cpu_a.interrupts[0] == (unsigned char)level)
        g_cpu_a.interrupts[0] = 0;
}

static void cpu_b_iack(unsigned level) {
    if (g_cpu_b.interrupts[0] == (unsigned char)level)
        g_cpu_b.interrupts[0] = 0;
}

/* ---- Z80 Audio CPU memory map ---- */

static uint8_t z80_read_byte(uint32_t a) {
    a &= 0xffff;
    if (a < 0x4000) return g_roms->audiocpu[a];
    if (a < 0x8000) return g_roms->audiocpu[0x10000 + (g_sound_bank * 0x4000) + (a - 0x4000)];
    if (a >= 0xc000 && a < 0xe000) return g_ram_z80[a - 0xc000];
    if (a >= 0xe000 && a < 0xe004) return g_ym ? ym2610_read(g_ym, (int)(a & 3)) : 0;
    if (a == 0xe201) return tc0140syt_slave_comm_r();
    return 0;
}

static void z80_write_byte(uint32_t a, uint8_t d) {
    a &= 0xffff;
    if (a >= 0xc000 && a < 0xe000) {
        g_ram_z80[a - 0xc000] = d;
        return;
    }
    if (a >= 0xe000 && a < 0xe004) {
        if (g_ym) ym2610_write(g_ym, (int)(a & 3), d);
        return;
    }
    if (a == 0xe200) { tc0140syt_slave_port_w(d); return; }
    if (a == 0xe201) { tc0140syt_slave_comm_w(d); return; }
    if (a >= 0xe400 && a < 0xe404) { g_pan[a & 3] = d; return; }
    if (a == 0xf200) {
        g_sound_bank = (d - 1) & 7;
        if (g_sound_bank > 6) g_sound_bank &= 6;
        Cz80_Set_Fetch(&g_cpu_z, 0x4000, 0x7fff,
                       (uptr)(g_roms->audiocpu + 0x10000 + g_sound_bank * 0x4000));
        return;
    }
}

static uint8_t z80_in(uint16_t p) { (void)p; return 0xff; }
static void z80_out(uint16_t p, uint8_t d) { (void)p; (void)d; }

/* ---- Lifecycle ---- */

int sci_machine_init(const sci_roms_t *roms) {
    int i;
    if (!roms || !roms->loaded) {
        LOG_ERR(SCI_SUB_CPU_A, "sci_machine_init called with unloaded ROMs");
        return -1;
    }
    g_roms = roms;
    g_rom_a = (uint16_t *)roms->maincpu;
    g_rom_b = (uint16_t *)roms->subcpu;

    g_input.dswa = 0xfe;  /* Upright, SW A:2 off, SERVICE off(H), Demo Sounds ON(H), 1C/1C */
    g_input.dswb = 0xfe;  /* 60s, 3 turbos, 360 deg, damage clear ON, siren normal */
    g_input.in0  = 0xff;
    g_input.in1  = 0xef;  /* bit4 gear is active high */
    g_input.steer = 0x80;

    if (sci_video_init(&g_video, roms) != 0) return -2;

    sci_sub_set_state(SCI_SUB_CPU_A, SCI_STATE_INITING, "FAME 68K 12MHz");
    sci_sub_set_state(SCI_SUB_CPU_B, SCI_STATE_INITING, "FAME 68K 12MHz");
    sci_sub_set_state(SCI_SUB_Z80,   SCI_STATE_INITING, "CZ80 4MHz");
    sci_sub_set_state(SCI_SUB_AUDIO, SCI_STATE_INITING, "YM2610 8MHz");

    fm68k_init();

    memset(&g_cpu_a, 0, sizeof(g_cpu_a));
    g_cpu_a.read_byte  = cpua_read_byte;
    g_cpu_a.read_word  = cpua_read_word;
    g_cpu_a.read_long  = cpua_read_long;
    g_cpu_a.write_byte = cpua_write_byte;
    g_cpu_a.write_word = cpua_write_word;
    g_cpu_a.write_long = cpua_write_long;
    g_cpu_a.iack_handler = cpu_a_iack;
    /* Bank size = 64 KB (0x10000); ROM A is 0x000000-0x07ffff (banks 0..7) */
    for (i = 0; i < 8; i++) {
        g_cpu_a.Fetch[i] = (uintptr_t)g_rom_a;
    }

    memset(&g_cpu_b, 0, sizeof(g_cpu_b));
    g_cpu_b.read_byte  = cpub_read_byte;
    g_cpu_b.read_word  = cpub_read_word;
    g_cpu_b.read_long  = cpub_read_long;
    g_cpu_b.write_byte = cpub_write_byte;
    g_cpu_b.write_word = cpub_write_word;
    g_cpu_b.write_long = cpub_write_long;
    g_cpu_b.iack_handler = cpu_b_iack;
    for (i = 0; i < 2; i++) {
        g_cpu_b.Fetch[i] = (uintptr_t)g_rom_b;
    }

    Cz80_Init(&g_cpu_z);
    Cz80_Set_ReadB(&g_cpu_z, z80_read_byte);
    Cz80_Set_WriteB(&g_cpu_z, z80_write_byte);
    Cz80_Set_INPort(&g_cpu_z, z80_in);
    Cz80_Set_OUTPort(&g_cpu_z, z80_out);
    Cz80_Set_Fetch(&g_cpu_z, 0x0000, 0x3fff, (uptr)g_roms->audiocpu);
    Cz80_Set_Fetch(&g_cpu_z, 0x4000, 0x7fff, (uptr)(g_roms->audiocpu + 0x10000));
    Cz80_Set_Fetch(&g_cpu_z, 0xc000, 0xdfff, (uptr)g_ram_z80);

    tc0140syt_init(syt_nmi_cb, syt_reset_cb);
    ssg_init(&g_ssg, YM_CLOCK, SCI_AUDIO_RATE);
    g_ym = ym2610_init(&g_ssg, NULL, YM_CLOCK, SCI_AUDIO_RATE,
                       roms->ym_adpcm, SCI_YM_SIZE,
                       roms->ym_deltat, SCI_YM_DT_SIZE,
                       ym_timer_handler, ym_irq_handler, &g_ssg_cb);
    if (!g_ym) {
        LOG_ERR(SCI_SUB_AUDIO, "ym2610_init failed");
        sci_sub_set_state(SCI_SUB_AUDIO, SCI_STATE_FAILED, "ym2610_init fail");
    } else {
        sci_sub_set_state(SCI_SUB_AUDIO, SCI_STATE_READY, "YM2610+SSG OK");
    }

    sci_machine_reset();
    sci_sub_set_state(SCI_SUB_CPU_A, SCI_STATE_RUNNING, "OK");
    sci_sub_set_state(SCI_SUB_CPU_B, SCI_STATE_RUNNING, "OK");
    sci_sub_set_state(SCI_SUB_Z80,   SCI_STATE_RUNNING, "OK");
    sci_sub_set_state(SCI_SUB_INPUT, SCI_STATE_READY,   "TC0220IOC+steer");
    return 0;
}

void sci_machine_reset(void) {
    memset(g_ram_a0, 0, sizeof(g_ram_a0));
    memset(g_ram_shared, 0, sizeof(g_ram_shared));
    memset(g_ram_a1, 0, sizeof(g_ram_a1));
    memset(g_ram_b, 0, sizeof(g_ram_b));
    memset(g_ram_z80, 0, sizeof(g_ram_z80));
    memset(g_tc0220_regs, 0, sizeof(g_tc0220_regs));
    g_pan[0] = g_pan[1] = g_pan[2] = g_pan[3] = 255;
    g_sound_bank = 0;
    g_z80_reset = 0;
    g_sci_int6 = 0;
    g_frame = 0;
    g_audio_total = 0;
    g_ym_timer_en[0] = g_ym_timer_en[1] = 0;

    sci_video_reset(&g_video);
    tc0140syt_reset();
    if (g_ym) ym2610_reset_chip(g_ym);

    fm68k_reset(&g_cpu_a);
    fm68k_reset(&g_cpu_b);
    Cz80_Set_Fetch(&g_cpu_z, 0x4000, 0x7fff, (uptr)(g_roms->audiocpu + 0x10000));
    Cz80_Reset(&g_cpu_z);

    LOG_INFO(SCI_SUB_CPU_A, "Reset complete: PC_A=%06X SP_A=%08X | PC_B=%06X SP_B=%08X",
             (unsigned)fm68k_get_pc(&g_cpu_a), (unsigned)g_cpu_a.areg[7].D,
             (unsigned)fm68k_get_pc(&g_cpu_b), (unsigned)g_cpu_b.areg[7].D);
}

void sci_machine_shutdown(void) {
    if (g_ym) {
        ym2610_shutdown(g_ym);
        g_ym = NULL;
    }
    sci_video_free(&g_video);
}

void sci_machine_set_input(const sci_input_t *in) {
    if (in) g_input = *in;
}

void sci_machine_get_input(sci_input_t *out) {
    if (out) *out = g_input;
}

static void step_ym_timers(int z80_cycles) {
    int c;
    if (!g_ym) return;
    for (c = 0; c < 2; c++) {
        if (!g_ym_timer_en[c]) continue;
        g_ym_timer_rem[c] -= (double)z80_cycles;
        while (g_ym_timer_rem[c] <= 0.0 && g_ym_timer_en[c]) {
            ym2610_timer_over(g_ym, c);
            g_ym_timer_rem[c] += g_ym_timer_period[c];
            if (g_ym_timer_period[c] <= 1.0) break;
        }
    }
}

void sci_machine_run_frame(int render_video, int16_t *audio_out, int audio_frames) {
    int s;
    g_frame++;
    sci_log_set_frame(g_frame);

    /* VBlank interrupts matching sci_interrupt in taito_z.c:
     *   - CPU A gets INT4 every frame, and INT6 on alternating frames (~200k-500 cycles later)
     *   - CPU B gets INT4 every frame
     */
    g_sci_int6 = !g_sci_int6;
    g_cpu_a.interrupts[0] = 4;
    g_cpu_b.interrupts[0] = 4;

    for (s = 0; s < INTERLEAVE_SLICES; s++) {
        if (g_sci_int6 && s == INTERLEAVE_SLICES - 1) {
            g_cpu_a.interrupts[0] = 6;
        }
        fm68k_emulate(&g_cpu_a, M68K_SLICE, fm68k_reason_emulate);
        fm68k_emulate(&g_cpu_b, M68K_SLICE, fm68k_reason_emulate);
        if (!g_z80_reset) {
            int ran = Cz80_Exec(&g_cpu_z, Z80_SLICE);
            step_ym_timers(ran > 0 ? ran : Z80_SLICE);
        }
    }

    if (render_video) {
        sci_video_render(&g_video);
        sci_sub_set_state(SCI_SUB_VIDEO, SCI_STATE_RUNNING, "active");
    }

    if (audio_out && audio_frames > 0 && g_ym) {
        int n = audio_frames > (int)(SCI_FRAME_SAMPLES + 64) ? (int)(SCI_FRAME_SAMPLES + 64) : audio_frames;
        FMSAMPLE *ptrs[2] = { g_ym_buf_l, g_ym_buf_r };
        int i;
        int p1r = g_pan[0], p1l = g_pan[1];
        int p2r = g_pan[2], p2l = g_pan[3];
        ym2610_update_one(g_ym, ptrs, n);
        for (i = 0; i < n; i++) {
            int ssg = ssg_render_sample(&g_ssg) >> 2;
            int yl = (int)g_ym_buf_l[i];
            int yr = (int)g_ym_buf_r[i];
            /* Exact MAME taito_z.c pan matrix (0xe400..0xe403):
             *   pan[0] = 2610.1 -> R,  pan[1] = 2610.1 -> L
             *   pan[2] = 2610.2 -> R,  pan[3] = 2610.2 -> L */
            int l = ((p1l == 255) ? yl : ((yl * p1l * 257) >> 16))
                  + ((p2l == 255) ? yr : ((yr * p2l * 257) >> 16)) + ssg;
            int r = ((p1r == 255) ? yl : ((yl * p1r * 257) >> 16))
                  + ((p2r == 255) ? yr : ((yr * p2r * 257) >> 16)) + ssg;
            /* Audio normalization: +10.9 dB (3.5x) boost from measured YM2610 max peak
             * with soft-knee limiter above 75% FS (24576) to prevent harsh clipping. */
            l = (l * 7) >> 1;
            r = (r * 7) >> 1;
            if (l > 24576) l = 24576 + ((l - 24576) >> 2);
            else if (l < -24576) l = -24576 - (((-l) - 24576) >> 2);
            if (r > 24576) r = 24576 + ((r - 24576) >> 2);
            else if (r < -24576) r = -24576 - (((-r) - 24576) >> 2);
            if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
            audio_out[i * 2 + 0] = (int16_t)l;
            audio_out[i * 2 + 1] = (int16_t)r;
        }
        g_audio_total += (uint32_t)n;
        sci_sub_set_state(SCI_SUB_AUDIO, SCI_STATE_RUNNING, "YM2610 active");
    }
}

const sci_video_t *sci_machine_get_video(void) { return &g_video; }
uint32_t sci_machine_get_frame(void)           { return g_frame; }
uint32_t sci_machine_get_pc_a(void)            { return (uint32_t)fm68k_get_pc(&g_cpu_a); }
uint32_t sci_machine_get_pc_b(void)            { return (uint32_t)fm68k_get_pc(&g_cpu_b); }
uint16_t sci_machine_get_pc_z(void)            { return (uint16_t)Cz80_Get_Reg(&g_cpu_z, CZ80_PC); }
uint32_t sci_machine_get_audio_total(void)     { return g_audio_total; }
uint32_t sci_machine_get_mem_kb(void) {
    return (uint32_t)((SCI_MAINCPU_SIZE + SCI_SUBCPU_SIZE + SCI_AUDIOCPU_SIZE +
                       SCI_GFX1_SIZE + SCI_GFX2_SIZE + SCI_GFX3_SIZE +
                       SCI_SPRMAP_SIZE + SCI_YM_SIZE + SCI_YM_DT_SIZE +
                       sizeof(g_video) + sizeof(g_ram_a0) + sizeof(g_ram_shared) +
                       sizeof(g_ram_a1) + sizeof(g_ram_b)) / 1024);
}

/* ---- Save / Load State (pointer-free, endian-checked) ---- */

#define SCI_STATE_MAGIC   0x53434953U /* 'SCIS' */
#define SCI_STATE_VERSION 2U

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t host_be;
    uint32_t frame;
    uint32_t audio_total;
    uint32_t sound_bank;
    uint32_t z80_reset;
    uint32_t sci_int6;
} sci_state_hdr_t;

typedef struct {
    uint32_t dreg[8];
    uint32_t areg[8];
    uint32_t asp;
    uint32_t pc;
    uint8_t  interrupts[8];
    uint16_t sr;
    uint16_t execinfo;
    int32_t  io_cycle_counter;
    uint32_t opcode;
    int32_t  cycles_needed;
    uint32_t flags[8];
    uint8_t  not_polling;
    uint8_t  pad[3];
} sci_m68k_snap_t;

typedef struct {
    uint32_t regs[19]; /* CZ80_PC..CZ80_IRQ */
} sci_z80_snap_t;

static void m68k_snap_save(const M68K_CONTEXT *c, sci_m68k_snap_t *s) {
    int i;
    for (i = 0; i < 8; i++) {
        s->dreg[i] = c->dreg[i].D;
        s->areg[i] = c->areg[i].D;
        s->interrupts[i] = c->interrupts[i];
    }
    s->asp = c->asp;
    s->pc = (uint32_t)fm68k_get_pc(c);
    s->sr = c->sr;
    s->execinfo = (uint16_t)(c->execinfo & ~M68K_RUNNING);
    s->io_cycle_counter = c->io_cycle_counter;
    s->opcode = c->Opcode;
    s->cycles_needed = c->cycles_needed;
    s->flags[0] = c->flag_C; s->flags[1] = c->flag_V;
    s->flags[2] = c->flag_NotZ; s->flags[3] = c->flag_N;
    s->flags[4] = c->flag_X; s->flags[5] = c->flag_T;
    s->flags[6] = c->flag_S; s->flags[7] = c->flag_I;
    s->not_polling = c->not_polling;
    s->pad[0] = s->pad[1] = s->pad[2] = 0;
}

static void m68k_snap_load(M68K_CONTEXT *c, const sci_m68k_snap_t *s) {
    int i;
    for (i = 0; i < 8; i++) {
        c->dreg[i].D = s->dreg[i];
        c->areg[i].D = s->areg[i];
        c->interrupts[i] = s->interrupts[i];
    }
    c->asp = s->asp;
    c->pc = s->pc;
    c->sr = s->sr;
    c->execinfo = (uint16_t)(s->execinfo & ~M68K_RUNNING);
    c->io_cycle_counter = s->io_cycle_counter;
    c->Opcode = s->opcode;
    c->cycles_needed = s->cycles_needed;
    c->flag_C = s->flags[0]; c->flag_V = s->flags[1];
    c->flag_NotZ = s->flags[2]; c->flag_N = s->flags[3];
    c->flag_X = s->flags[4]; c->flag_T = s->flags[5];
    c->flag_S = s->flags[6]; c->flag_I = s->flags[7];
    c->not_polling = s->not_polling;
}

static void z80_snap_save(cz80_struc *z, sci_z80_snap_t *s) {
    int i;
    for (i = 0; i < 19; i++) {
        s->regs[i] = Cz80_Get_Reg(z, CZ80_PC + i);
    }
}

static void z80_snap_load(cz80_struc *z, const sci_z80_snap_t *s) {
    int i;
    for (i = 0; i < 19; i++) {
        Cz80_Set_Reg(z, CZ80_PC + i, s->regs[i]);
    }
}

static uint32_t is_host_be(void) {
    const uint16_t v = 0x0102;
    return (*(const uint8_t *)&v == 0x01) ? 1U : 0U;
}

int sci_machine_state_exists(const char *path) {
    FILE *fp;
    sci_state_hdr_t hdr;
    if (!path || !path[0]) return 0;
    fp = fopen(path, "rb");
    if (!fp) return 0;
    if (fread(&hdr, sizeof(hdr), 1, fp) != 1 ||
        hdr.magic != SCI_STATE_MAGIC ||
        hdr.version != SCI_STATE_VERSION ||
        hdr.host_be != is_host_be()) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    return 1;
}

int sci_machine_save_state(const char *path) {
    FILE *fp;
    sci_state_hdr_t hdr;
    sci_m68k_snap_t ma, mb;
    sci_z80_snap_t mz;
    uint8_t syt[13];
    uint32_t ym_sz = ym2610_state_size();
    void *ym_buf = NULL;
    int ok = 1;

    if (!path || !path[0] || !g_roms) return -1;
    ym_buf = malloc(ym_sz);
    if (!ym_buf) return -2;
    fp = fopen(path, "wb");
    if (!fp) {
        free(ym_buf);
        LOG_ERR(SCI_SUB_LOG, "Save state open failed: %s", path);
        return -2;
    }

    hdr.magic = SCI_STATE_MAGIC;
    hdr.version = SCI_STATE_VERSION;
    hdr.host_be = is_host_be();
    hdr.frame = g_frame;
    hdr.audio_total = g_audio_total;
    hdr.sound_bank = (uint32_t)g_sound_bank;
    hdr.z80_reset = (uint32_t)g_z80_reset;
    hdr.sci_int6 = (uint32_t)g_sci_int6;

    m68k_snap_save(&g_cpu_a, &ma);
    m68k_snap_save(&g_cpu_b, &mb);
    z80_snap_save(&g_cpu_z, &mz);
    tc0140syt_save(syt);
    memset(ym_buf, 0, ym_sz);
    if (g_ym) ym2610_save_chip(g_ym, ym_buf);

    ok &= (fwrite(&hdr, sizeof(hdr), 1, fp) == 1);
    ok &= (fwrite(&ma, sizeof(ma), 1, fp) == 1);
    ok &= (fwrite(&mb, sizeof(mb), 1, fp) == 1);
    ok &= (fwrite(&mz, sizeof(mz), 1, fp) == 1);
    ok &= (fwrite(g_ram_a0, sizeof(g_ram_a0), 1, fp) == 1);
    ok &= (fwrite(g_ram_shared, sizeof(g_ram_shared), 1, fp) == 1);
    ok &= (fwrite(g_ram_a1, sizeof(g_ram_a1), 1, fp) == 1);
    ok &= (fwrite(g_ram_b, sizeof(g_ram_b), 1, fp) == 1);
    ok &= (fwrite(g_ram_z80, sizeof(g_ram_z80), 1, fp) == 1);
    ok &= (fwrite(g_tc0220_regs, sizeof(g_tc0220_regs), 1, fp) == 1);
    ok &= (fwrite(g_pan, sizeof(g_pan), 1, fp) == 1);
    ok &= (fwrite(g_ym_timer_en, sizeof(g_ym_timer_en), 1, fp) == 1);
    ok &= (fwrite(g_ym_timer_rem, sizeof(g_ym_timer_rem), 1, fp) == 1);
    ok &= (fwrite(g_ym_timer_period, sizeof(g_ym_timer_period), 1, fp) == 1);
    ok &= (fwrite(&g_ssg, sizeof(g_ssg), 1, fp) == 1);
    ok &= (fwrite(syt, sizeof(syt), 1, fp) == 1);
    ok &= (fwrite(&ym_sz, sizeof(ym_sz), 1, fp) == 1);
    ok &= (fwrite(ym_buf, ym_sz, 1, fp) == 1);
    free(ym_buf);
    ok &= (fwrite(g_video.pal_ram, sizeof(g_video.pal_ram), 1, fp) == 1);
    ok &= (fwrite(g_video.scn_ram, sizeof(g_video.scn_ram), 1, fp) == 1);
    ok &= (fwrite(g_video.scn_ctrl, sizeof(g_video.scn_ctrl), 1, fp) == 1);
    ok &= (fwrite(g_video.rod_ram, sizeof(g_video.rod_ram), 1, fp) == 1);
    ok &= (fwrite(g_video.spr_ram, sizeof(g_video.spr_ram), 1, fp) == 1);
    ok &= (fwrite(&g_video.sci_spriteframe, 1, 1, fp) == 1);
    ok &= (fwrite(&g_video.layer_disable, 1, 1, fp) == 1);
    ok &= (fwrite(&g_video.dblwidth, 1, 1, fp) == 1);
    ok &= (fwrite(&g_video.flipscreen, 1, 1, fp) == 1);
    ok &= (fwrite(&g_video.bottomlayer, 1, 1, fp) == 1);

    fflush(fp);
    fclose(fp);
    if (!ok) {
        LOG_ERR(SCI_SUB_LOG, "Save state write error: %s", path);
        return -3;
    }
    LOG_INFO(SCI_SUB_LOG, "Saved state: %s (F%u)", path, (unsigned)g_frame);
    return 0;
}

int sci_machine_load_state(const char *path) {
    FILE *fp;
    sci_state_hdr_t hdr;
    sci_m68k_snap_t ma, mb;
    sci_z80_snap_t mz;
    uint8_t syt[13];
    uint32_t ym_sz = 0;
    void *ym_buf = NULL;
    int ok = 1;

    if (!path || !path[0] || !g_roms) return -1;
    fp = fopen(path, "rb");
    if (!fp) return -2;

    if (fread(&hdr, sizeof(hdr), 1, fp) != 1 ||
        hdr.magic != SCI_STATE_MAGIC ||
        hdr.version != SCI_STATE_VERSION ||
        hdr.host_be != is_host_be()) {
        fclose(fp);
        LOG_WARN(SCI_SUB_LOG, "Invalid state file: %s", path);
        return -3;
    }

    ok &= (fread(&ma, sizeof(ma), 1, fp) == 1);
    ok &= (fread(&mb, sizeof(mb), 1, fp) == 1);
    ok &= (fread(&mz, sizeof(mz), 1, fp) == 1);
    ok &= (fread(g_ram_a0, sizeof(g_ram_a0), 1, fp) == 1);
    ok &= (fread(g_ram_shared, sizeof(g_ram_shared), 1, fp) == 1);
    ok &= (fread(g_ram_a1, sizeof(g_ram_a1), 1, fp) == 1);
    ok &= (fread(g_ram_b, sizeof(g_ram_b), 1, fp) == 1);
    ok &= (fread(g_ram_z80, sizeof(g_ram_z80), 1, fp) == 1);
    ok &= (fread(g_tc0220_regs, sizeof(g_tc0220_regs), 1, fp) == 1);
    ok &= (fread(g_pan, sizeof(g_pan), 1, fp) == 1);
    ok &= (fread(g_ym_timer_en, sizeof(g_ym_timer_en), 1, fp) == 1);
    ok &= (fread(g_ym_timer_rem, sizeof(g_ym_timer_rem), 1, fp) == 1);
    ok &= (fread(g_ym_timer_period, sizeof(g_ym_timer_period), 1, fp) == 1);
    ok &= (fread(&g_ssg, sizeof(g_ssg), 1, fp) == 1);
    ok &= (fread(syt, sizeof(syt), 1, fp) == 1);
    ok &= (fread(&ym_sz, sizeof(ym_sz), 1, fp) == 1);
    if (ok && ym_sz == ym2610_state_size()) {
        ym_buf = malloc(ym_sz);
        if (ym_buf) ok &= (fread(ym_buf, ym_sz, 1, fp) == 1);
        else ok = 0;
    } else {
        ok = 0;
    }
    ok &= (fread(g_video.pal_ram, sizeof(g_video.pal_ram), 1, fp) == 1);
    ok &= (fread(g_video.scn_ram, sizeof(g_video.scn_ram), 1, fp) == 1);
    ok &= (fread(g_video.scn_ctrl, sizeof(g_video.scn_ctrl), 1, fp) == 1);
    ok &= (fread(g_video.rod_ram, sizeof(g_video.rod_ram), 1, fp) == 1);
    ok &= (fread(g_video.spr_ram, sizeof(g_video.spr_ram), 1, fp) == 1);
    ok &= (fread(&g_video.sci_spriteframe, 1, 1, fp) == 1);
    ok &= (fread(&g_video.layer_disable, 1, 1, fp) == 1);
    ok &= (fread(&g_video.dblwidth, 1, 1, fp) == 1);
    ok &= (fread(&g_video.flipscreen, 1, 1, fp) == 1);
    ok &= (fread(&g_video.bottomlayer, 1, 1, fp) == 1);
    fclose(fp);

    if (!ok) {
        if (ym_buf) free(ym_buf);
        LOG_ERR(SCI_SUB_LOG, "State file truncated: %s", path);
        return -4;
    }

    g_frame = hdr.frame;
    g_audio_total = hdr.audio_total;
    g_sound_bank = (int)(hdr.sound_bank & 7);
    if (g_sound_bank > 6) g_sound_bank &= 6;
    g_z80_reset = (int)hdr.z80_reset;
    g_sci_int6 = (int)hdr.sci_int6;

    m68k_snap_load(&g_cpu_a, &ma);
    m68k_snap_load(&g_cpu_b, &mb);
    Cz80_Set_Fetch(&g_cpu_z, 0x4000, 0x7fff,
                   (uptr)(g_roms->audiocpu + 0x10000 + g_sound_bank * 0x4000));
    z80_snap_load(&g_cpu_z, &mz);
    tc0140syt_load(syt);
    if (g_ym && ym_buf) ym2610_load_chip(g_ym, ym_buf);
    if (ym_buf) free(ym_buf);
    sci_video_postload(&g_video);
    sci_video_render(&g_video);

    LOG_INFO(SCI_SUB_LOG, "Loaded state: %s (F%u)", path, (unsigned)g_frame);
    return 0;
}
