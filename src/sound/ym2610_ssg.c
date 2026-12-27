/* Lightweight AY-3-8910 / YM2149 SSG synthesizer for YM2610 */
#include "ym2610_ssg.h"
#include <string.h>

/* Standard AY-3-8910 logarithmic volume table (0..15 -> 0..1023) */
static const uint16_t k_ssg_vol[16] = {
    0, 14, 20, 29, 41, 58, 82, 116,
    164, 232, 328, 464, 656, 928, 1312, 1856
};

static void ssg_update_step(ssg_state_t *s) {
    /* SSG ticks at clock / 32 (YM2610 internal divider) */
    uint32_t tick_hz = s->clock / 32;
    if (s->sample_rate == 0) s->sample_rate = 48000;
    s->phase_step = (uint32_t)(((uint64_t)tick_hz << 16) / s->sample_rate);
}

void ssg_init(ssg_state_t *s, uint32_t clock, uint32_t sample_rate) {
    memset(s, 0, sizeof(*s));
    s->clock = clock ? clock : 8000000;
    s->sample_rate = sample_rate ? sample_rate : 48000;
    s->rng = 1;
    ssg_update_step(s);
}

void ssg_reset(void *param) {
    ssg_state_t *s = (ssg_state_t *)param;
    uint32_t clk = s->clock;
    uint32_t sr = s->sample_rate;
    ssg_init(s, clk, sr);
}

void ssg_set_clock(void *param, int clock) {
    ssg_state_t *s = (ssg_state_t *)param;
    if (clock > 0) {
        s->clock = (uint32_t)clock;
        ssg_update_step(s);
    }
}

void ssg_write(void *param, int address, int data) {
    ssg_state_t *s = (ssg_state_t *)param;
    if ((address & 1) == 0) {
        s->addr = (uint8_t)(data & 0x0f);
    } else {
        uint8_t r = s->addr;
        uint8_t v = (uint8_t)data;
        s->regs[r] = v;
        switch (r) {
            case 0: case 1:
                s->period[0] = (uint32_t)(s->regs[0] | ((s->regs[1] & 0x0f) << 8));
                if (s->period[0] == 0) s->period[0] = 1;
                break;
            case 2: case 3:
                s->period[1] = (uint32_t)(s->regs[2] | ((s->regs[3] & 0x0f) << 8));
                if (s->period[1] == 0) s->period[1] = 1;
                break;
            case 4: case 5:
                s->period[2] = (uint32_t)(s->regs[4] | ((s->regs[5] & 0x0f) << 8));
                if (s->period[2] == 0) s->period[2] = 1;
                break;
            case 6:
                s->period_noise = (uint32_t)(v & 0x1f);
                if (s->period_noise == 0) s->period_noise = 1;
                break;
            case 11: case 12:
                s->period_env = (uint32_t)(s->regs[11] | (s->regs[12] << 8));
                if (s->period_env == 0) s->period_env = 1;
                break;
            case 13:
                s->env_attack = (v & 0x04) ? 1 : 0;
                s->env_alt    = (v & 0x02) ? 1 : 0;
                s->env_hold   = (v & 0x01) ? 1 : 0;
                s->env_cont   = (v & 0x08) ? 1 : 0;
                s->env_step   = 0;
                s->env_vol    = s->env_attack ? 0 : 15;
                s->count_env  = 0;
                break;
            default:
                break;
        }
    }
}

int ssg_read(void *param) {
    ssg_state_t *s = (ssg_state_t *)param;
    return s->regs[s->addr & 0x0f];
}

int ssg_render_sample(ssg_state_t *s) {
    int ch, out = 0;
    uint32_t ticks;
    uint8_t mixer = s->regs[7];

    s->phase_acc += s->phase_step;
    ticks = s->phase_acc >> 16;
    s->phase_acc &= 0xffff;

    while (ticks--) {
        for (ch = 0; ch < 3; ch++) {
            uint32_t p = s->period[ch] ? s->period[ch] : 1;
            if (++s->count[ch] >= p) {
                s->count[ch] = 0;
                s->out[ch] ^= 1;
            }
        }
        if (++s->count_noise >= (s->period_noise ? s->period_noise * 2 : 2)) {
            uint32_t bit;
            s->count_noise = 0;
            bit = ((s->rng ^ (s->rng >> 3)) & 1);
            s->rng = (s->rng >> 1) | (bit << 16);
            s->out_noise = (uint8_t)(s->rng & 1);
        }
        if (++s->count_env >= (s->period_env ? s->period_env * 2 : 2)) {
            s->count_env = 0;
            if (s->env_step < 15) {
                s->env_step++;
                s->env_vol = s->env_attack ? s->env_step : (uint8_t)(15 - s->env_step);
            } else if (!s->env_cont) {
                s->env_vol = 0;
            } else if (s->env_hold) {
                s->env_vol = (s->env_attack ^ s->env_alt) ? 15 : 0;
            } else {
                s->env_step = 0;
                if (s->env_alt) s->env_attack ^= 1;
                s->env_vol = s->env_attack ? 0 : 15;
            }
        }
    }

    for (ch = 0; ch < 3; ch++) {
        uint8_t tone_off  = (mixer >> ch) & 1;
        uint8_t noise_off = (mixer >> (ch + 3)) & 1;
        uint8_t active = (tone_off | s->out[ch]) & (noise_off | s->out_noise);
        if (active) {
            uint8_t amp = s->regs[8 + ch];
            uint8_t v = (amp & 0x10) ? s->env_vol : (amp & 0x0f);
            out += k_ssg_vol[v];
        }
    }
    return out; /* approx 0..5568 */
}
