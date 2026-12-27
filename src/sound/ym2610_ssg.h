#ifndef SCI_YM2610_SSG_H
#define SCI_YM2610_SSG_H

#include <stdint.h>

typedef struct {
    uint8_t  regs[16];
    uint8_t  addr;
    uint32_t clock;
    uint32_t sample_rate;
    uint32_t count[3];
    uint32_t period[3];
    uint8_t  out[3];
    uint32_t count_noise;
    uint32_t period_noise;
    uint32_t rng;
    uint8_t  out_noise;
    uint32_t count_env;
    uint32_t period_env;
    uint8_t  env_step;
    uint8_t  env_vol;
    uint8_t  env_hold;
    uint8_t  env_attack;
    uint8_t  env_alt;
    uint8_t  env_cont;
    uint32_t phase_acc;
    uint32_t phase_step; /* fixed-point 16.16 */
} ssg_state_t;

void ssg_init(ssg_state_t *s, uint32_t clock, uint32_t sample_rate);
void ssg_reset(void *param);
void ssg_set_clock(void *param, int clock);
void ssg_write(void *param, int address, int data);
int  ssg_read(void *param);
int  ssg_render_sample(ssg_state_t *s);

#endif /* SCI_YM2610_SSG_H */
