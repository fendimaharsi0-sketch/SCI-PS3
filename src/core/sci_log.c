#include "sci_log.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static FILE *g_log_fp = NULL;
static char g_log_path[256] = "";
static sci_log_level_t g_min_level = SCI_LOG_INFO;
static uint32_t g_seq = 0;
static uint32_t g_frame = 0;
static uint32_t g_err_count = 0;
static uint32_t g_warn_count = 0;

/* Buffered persistent file writes to avoid stalling rendering frames */
#define FILE_BUF_SIZE 8192
static char g_file_buf[FILE_BUF_SIZE];
static int g_file_buf_pos = 0;

static char g_ring[SCI_LOG_RING_LINES][SCI_LOG_LINE_MAX];
static int g_ring_head = 0;
static int g_ring_count = 0;

static sci_sub_state_t g_sub_state[SCI_SUB_COUNT];
static char g_sub_note[SCI_SUB_COUNT][48];

static const char *g_sub_names[SCI_SUB_COUNT] = {
    "LOG", "ROM", "CPU_A", "CPU_B", "Z80", "VIDEO", "AUDIO", "INPUT", "RENDER"
};

static const char *g_state_names[6] = {
    "UNINIT", "INITING", "READY", "RUNNING", "DEGRADED", "FAILED"
};

static const char *g_level_names[4] = {
    "ERR", "WRN", "INF", "DBG"
};

static void buf_flush_locked(void) {
    if (g_log_fp && g_file_buf_pos > 0) {
        fwrite(g_file_buf, 1, (size_t)g_file_buf_pos, g_log_fp);
        fflush(g_log_fp);
        g_file_buf_pos = 0;
    }
}

void sci_log_init(const char *log_path, sci_log_level_t min_level) {
    int i;
    g_min_level = min_level;
    g_seq = 0;
    g_frame = 0;
    g_err_count = 0;
    g_warn_count = 0;
    g_ring_head = 0;
    g_ring_count = 0;
    g_file_buf_pos = 0;

    for (i = 0; i < SCI_SUB_COUNT; i++) {
        g_sub_state[i] = SCI_STATE_UNINIT;
        g_sub_note[i][0] = '\0';
    }

    if (g_log_fp) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }

    if (log_path && log_path[0]) {
        strncpy(g_log_path, log_path, sizeof(g_log_path) - 1);
        g_log_path[sizeof(g_log_path) - 1] = '\0';
        g_log_fp = fopen(g_log_path, "wb");
    } else {
        g_log_path[0] = '\0';
    }

    sci_sub_set_state(SCI_SUB_LOG, g_log_fp ? SCI_STATE_RUNNING : SCI_STATE_DEGRADED,
                      g_log_fp ? "file+ring" : "ring-only");
    LOG_INFO(SCI_SUB_LOG, "SCI-PS3 runtime log started (path=%s level=%d)",
             g_log_fp ? g_log_path : "<none>", (int)min_level);
}

void sci_log_shutdown(void) {
    LOG_INFO(SCI_SUB_LOG, "SCI-PS3 runtime log closing (errors=%u warnings=%u)",
             (unsigned)g_err_count, (unsigned)g_warn_count);
    buf_flush_locked();
    if (g_log_fp) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
}

void sci_log_flush(void) {
    buf_flush_locked();
}

void sci_log_set_level(sci_log_level_t min_level) {
    g_min_level = min_level;
}

void sci_log_set_frame(uint32_t frame) {
    g_frame = frame;
}

void sci_log_write(sci_log_level_t level, sci_subsystem_t sub, const char *fmt, ...) {
    char msg[SCI_LOG_LINE_MAX];
    char line[SCI_LOG_LINE_MAX];
    int n;
    va_list ap;

    if (level == SCI_LOG_ERROR) g_err_count++;
    else if (level == SCI_LOG_WARN) g_warn_count++;

    if (level > g_min_level) return;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    g_seq++;
    n = snprintf(line, sizeof(line), "[%05u F%05u %s %-6s] %s",
                 (unsigned)g_seq, (unsigned)g_frame,
                 g_level_names[(int)level & 3],
                 ((int)sub >= 0 && sub < SCI_SUB_COUNT) ? g_sub_names[sub] : "SYS",
                 msg);
    if (n < 0) n = 0;
    if (n >= (int)sizeof(line)) n = (int)sizeof(line) - 1;

    /* Copy into ring buffer for debug overlay */
    strncpy(g_ring[g_ring_head], line, SCI_LOG_LINE_MAX - 1);
    g_ring[g_ring_head][SCI_LOG_LINE_MAX - 1] = '\0';
    g_ring_head = (g_ring_head + 1) % SCI_LOG_RING_LINES;
    if (g_ring_count < SCI_LOG_RING_LINES) g_ring_count++;

    /* Output to stdout/console as well on host (or PS3 tty) */
#ifndef __PS3__
    fprintf(stdout, "%s\n", line);
#endif

    /* Buffer file output; flush immediately on ERROR or WARN */
    if (g_log_fp) {
        int needed = n + 1;
        if (g_file_buf_pos + needed >= FILE_BUF_SIZE) {
            buf_flush_locked();
        }
        if (needed < FILE_BUF_SIZE) {
            memcpy(g_file_buf + g_file_buf_pos, line, (size_t)n);
            g_file_buf[g_file_buf_pos + n] = '\n';
            g_file_buf_pos += needed;
        } else {
            fwrite(line, 1, (size_t)n, g_log_fp);
            fputc('\n', g_log_fp);
        }
        if (level <= SCI_LOG_WARN || g_frame < 10) {
            buf_flush_locked();
        }
    }
}

void sci_sub_set_state(sci_subsystem_t sub, sci_sub_state_t state, const char *note) {
    if ((int)sub < 0 || sub >= SCI_SUB_COUNT) return;
    if (g_sub_state[sub] == state) return;
    g_sub_state[sub] = state;
    if (note) {
        strncpy(g_sub_note[sub], note, sizeof(g_sub_note[sub]) - 1);
        g_sub_note[sub][sizeof(g_sub_note[sub]) - 1] = '\0';
    } else {
        g_sub_note[sub][0] = '\0';
    }
    LOG_INFO(sub, "STATE -> %s%s%s%s", g_state_names[(int)state],
             g_sub_note[sub][0] ? " (" : "",
             g_sub_note[sub][0] ? g_sub_note[sub] : "",
             g_sub_note[sub][0] ? ")" : "");
}

sci_sub_state_t sci_sub_get_state(sci_subsystem_t sub) {
    if ((int)sub < 0 || sub >= SCI_SUB_COUNT) return SCI_STATE_UNINIT;
    return g_sub_state[sub];
}

const char *sci_sub_name(sci_subsystem_t sub) {
    if ((int)sub < 0 || sub >= SCI_SUB_COUNT) return "?";
    return g_sub_names[sub];
}

const char *sci_sub_state_name(sci_sub_state_t state) {
    if ((int)state < 0 || state > SCI_STATE_FAILED) return "?";
    return g_state_names[(int)state];
}

const char *sci_sub_get_note(sci_subsystem_t sub) {
    if ((int)sub < 0 || sub >= SCI_SUB_COUNT) return "";
    return g_sub_note[sub];
}

int sci_log_get_recent(const char **out_lines, int max_lines) {
    int count = g_ring_count;
    int i, start;
    if (count > max_lines) count = max_lines;
    start = (g_ring_head - count + SCI_LOG_RING_LINES) % SCI_LOG_RING_LINES;
    for (i = 0; i < count; i++) {
        out_lines[i] = g_ring[(start + i) % SCI_LOG_RING_LINES];
    }
    return count;
}

void sci_log_get_counts(uint32_t *errors, uint32_t *warnings) {
    if (errors) *errors = g_err_count;
    if (warnings) *warnings = g_warn_count;
}

const char *sci_log_get_path(void) {
    return g_log_path;
}
