#ifndef SCI_TAITOSND_H
#define SCI_TAITOSND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*tc0140syt_nmi_cb_t)(void);
typedef void (*tc0140syt_reset_cb_t)(int asserted);

void tc0140syt_init(tc0140syt_nmi_cb_t nmi_cb, tc0140syt_reset_cb_t reset_cb);
void tc0140syt_reset(void);

/* Master side (68000 CPU A) */
void    tc0140syt_port_w(uint8_t data);
void    tc0140syt_comm_w(uint8_t data);
uint8_t tc0140syt_comm_r(void);

/* Slave side (Z80 audiocpu) */
void    tc0140syt_slave_port_w(uint8_t data);
void    tc0140syt_slave_comm_w(uint8_t data);
uint8_t tc0140syt_slave_comm_r(void);

/* Diagnostics */
uint8_t tc0140syt_get_status(void);
uint8_t tc0140syt_get_mainmode(void);
uint8_t tc0140syt_get_submode(void);

/* Save/Load state (13 bytes, pointer-free) */
void tc0140syt_save(uint8_t out[13]);
void tc0140syt_load(const uint8_t in[13]);

#ifdef __cplusplus
}
#endif

#endif /* SCI_TAITOSND_H */
