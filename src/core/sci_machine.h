#ifndef SCI_MACHINE_H
#define SCI_MACHINE_H

#include <stdint.h>
#include "sci_rom.h"
#include "sci_video.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SCI_AUDIO_RATE  48000
#define SCI_FRAME_SAMPLES (SCI_AUDIO_RATE / 60) /* 800 stereo frames per 60 Hz frame */

typedef struct {
    uint8_t dswa;
    uint8_t dswb;
    uint8_t in0;   /* active low: bit1=fire bit2=coin1 bit3=coin2 bit4=service1 bit5=brake */
    uint8_t in1;   /* active low except bit4=gear(high): bit0=turbo bit2=center bit3=start1 bit5=accel */
    uint8_t steer; /* 0x00 left, 0x80 center, 0xff right */
} sci_input_t;

int  sci_machine_init(const sci_roms_t *roms);
void sci_machine_reset(void);
void sci_machine_shutdown(void);

void sci_machine_set_input(const sci_input_t *in);
void sci_machine_run_frame(int render_video, int16_t *audio_out, int audio_frames);

const sci_video_t *sci_machine_get_video(void);
uint32_t sci_machine_get_frame(void);
uint32_t sci_machine_get_pc_a(void);
uint32_t sci_machine_get_pc_b(void);
uint16_t sci_machine_get_pc_z(void);
uint32_t sci_machine_get_audio_total(void);
uint32_t sci_machine_get_mem_kb(void);
void     sci_machine_get_input(sci_input_t *out);

int      sci_machine_save_state(const char *path);
int      sci_machine_load_state(const char *path);
int      sci_machine_state_exists(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* SCI_MACHINE_H */
