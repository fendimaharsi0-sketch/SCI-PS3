/* Standalone TC0140SYT 68K<->Z80 sound communication chip (from MAME 0.135 taitosnd.c) */
#include "taitosnd.h"
#include "../core/sci_log.h"
#include <string.h>

#define TC0140SYT_PORT01_FULL         (0x01)
#define TC0140SYT_PORT23_FULL         (0x02)
#define TC0140SYT_PORT01_FULL_MASTER  (0x04)
#define TC0140SYT_PORT23_FULL_MASTER  (0x08)

typedef struct {
    uint8_t slavedata[4];
    uint8_t masterdata[4];
    uint8_t mainmode;
    uint8_t submode;
    uint8_t status;
    uint8_t nmi_enabled;
    uint8_t nmi_req;
} tc0140syt_state_t;

static tc0140syt_state_t g_syt;
static tc0140syt_nmi_cb_t g_nmi_cb = NULL;
static tc0140syt_reset_cb_t g_reset_cb = NULL;

static void syt_interrupt_ctrl(void) {
    if (g_syt.nmi_req && g_syt.nmi_enabled) {
        if (g_nmi_cb) g_nmi_cb();
        g_syt.nmi_req = 0;
    }
}

void tc0140syt_init(tc0140syt_nmi_cb_t nmi_cb, tc0140syt_reset_cb_t reset_cb) {
    g_nmi_cb = nmi_cb;
    g_reset_cb = reset_cb;
    tc0140syt_reset();
}

void tc0140syt_reset(void) {
    memset(&g_syt, 0, sizeof(g_syt));
}

void tc0140syt_port_w(uint8_t data) {
    data &= 0x0f;
    g_syt.mainmode = data;
    if (data > 4) {
        LOG_WARN(SCI_SUB_AUDIO, "TC0140SYT master unknown mode %02x", data);
    }
}

void tc0140syt_comm_w(uint8_t data) {
    data &= 0x0f;
    switch (g_syt.mainmode) {
        case 0:
            g_syt.slavedata[g_syt.mainmode++] = data;
            break;
        case 1:
            g_syt.slavedata[g_syt.mainmode++] = data;
            g_syt.status |= TC0140SYT_PORT01_FULL;
            g_syt.nmi_req = 1;
            LOG_DBG(SCI_SUB_AUDIO, "SYT M->S 01: %x%x", g_syt.slavedata[1], g_syt.slavedata[0]);
            break;
        case 2:
            g_syt.slavedata[g_syt.mainmode++] = data;
            break;
        case 3:
            g_syt.slavedata[g_syt.mainmode++] = data;
            g_syt.status |= TC0140SYT_PORT23_FULL;
            g_syt.nmi_req = 1;
            LOG_DBG(SCI_SUB_AUDIO, "SYT M->S 23: %x%x", g_syt.slavedata[3], g_syt.slavedata[2]);
            break;
        case 4:
            if (g_reset_cb) g_reset_cb(data ? 1 : 0);
            break;
        default:
            LOG_WARN(SCI_SUB_AUDIO, "TC0140SYT master write mode %02x data %02x", g_syt.mainmode, data);
            break;
    }
}

uint8_t tc0140syt_comm_r(void) {
    switch (g_syt.mainmode) {
        case 0:
            return g_syt.masterdata[g_syt.mainmode++];
        case 1:
            g_syt.status &= (uint8_t)~TC0140SYT_PORT01_FULL_MASTER;
            return g_syt.masterdata[g_syt.mainmode++];
        case 2:
            return g_syt.masterdata[g_syt.mainmode++];
        case 3:
            g_syt.status &= (uint8_t)~TC0140SYT_PORT23_FULL_MASTER;
            return g_syt.masterdata[g_syt.mainmode++];
        case 4:
            return g_syt.status;
        default:
            return 0;
    }
}

void tc0140syt_slave_port_w(uint8_t data) {
    data &= 0x0f;
    g_syt.submode = data;
    if (data > 6) {
        LOG_WARN(SCI_SUB_AUDIO, "TC0140SYT slave unknown mode %02x", data);
    }
}

void tc0140syt_slave_comm_w(uint8_t data) {
    data &= 0x0f;
    switch (g_syt.submode) {
        case 0:
            g_syt.masterdata[g_syt.submode++] = data;
            break;
        case 1:
            g_syt.masterdata[g_syt.submode++] = data;
            g_syt.status |= TC0140SYT_PORT01_FULL_MASTER;
            break;
        case 2:
            g_syt.masterdata[g_syt.submode++] = data;
            break;
        case 3:
            g_syt.masterdata[g_syt.submode++] = data;
            g_syt.status |= TC0140SYT_PORT23_FULL_MASTER;
            break;
        case 4:
            break;
        case 5:
            g_syt.nmi_enabled = 0;
            break;
        case 6:
            g_syt.nmi_enabled = 1;
            break;
        default:
            break;
    }
    syt_interrupt_ctrl();
}

uint8_t tc0140syt_slave_comm_r(void) {
    uint8_t res = 0;
    switch (g_syt.submode) {
        case 0:
            res = g_syt.slavedata[g_syt.submode++];
            break;
        case 1:
            g_syt.status &= (uint8_t)~TC0140SYT_PORT01_FULL;
            res = g_syt.slavedata[g_syt.submode++];
            break;
        case 2:
            res = g_syt.slavedata[g_syt.submode++];
            break;
        case 3:
            g_syt.status &= (uint8_t)~TC0140SYT_PORT23_FULL;
            res = g_syt.slavedata[g_syt.submode++];
            break;
        case 4:
            res = g_syt.status;
            break;
        default:
            res = 0;
            break;
    }
    syt_interrupt_ctrl();
    return res;
}

uint8_t tc0140syt_get_status(void)   { return g_syt.status; }
uint8_t tc0140syt_get_mainmode(void) { return g_syt.mainmode; }
uint8_t tc0140syt_get_submode(void)  { return g_syt.submode; }

void tc0140syt_save(uint8_t out[13]) {
    out[0] = g_syt.slavedata[0];
    out[1] = g_syt.slavedata[1];
    out[2] = g_syt.slavedata[2];
    out[3] = g_syt.slavedata[3];
    out[4] = g_syt.masterdata[0];
    out[5] = g_syt.masterdata[1];
    out[6] = g_syt.masterdata[2];
    out[7] = g_syt.masterdata[3];
    out[8] = g_syt.mainmode;
    out[9] = g_syt.submode;
    out[10] = g_syt.status;
    out[11] = g_syt.nmi_enabled;
    out[12] = g_syt.nmi_req;
}

void tc0140syt_load(const uint8_t in[13]) {
    g_syt.slavedata[0] = in[0];
    g_syt.slavedata[1] = in[1];
    g_syt.slavedata[2] = in[2];
    g_syt.slavedata[3] = in[3];
    g_syt.masterdata[0] = in[4];
    g_syt.masterdata[1] = in[5];
    g_syt.masterdata[2] = in[6];
    g_syt.masterdata[3] = in[7];
    g_syt.mainmode = in[8] & 0x0f;
    g_syt.submode = in[9] & 0x0f;
    g_syt.status = in[10];
    g_syt.nmi_enabled = in[11];
    g_syt.nmi_req = in[12];
}
