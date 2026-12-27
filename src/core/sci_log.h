#ifndef SCI_LOG_H
#define SCI_LOG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SCI_LOG_ERROR = 0,
    SCI_LOG_WARN  = 1,
    SCI_LOG_INFO  = 2,
    SCI_LOG_DEBUG = 3
} sci_log_level_t;

typedef enum {
    SCI_SUB_LOG = 0,
    SCI_SUB_ROM,
    SCI_SUB_CPU_A,
    SCI_SUB_CPU_B,
    SCI_SUB_Z80,
    SCI_SUB_VIDEO,
    SCI_SUB_AUDIO,
    SCI_SUB_INPUT,
    SCI_SUB_RENDERER,
    SCI_SUB_COUNT
} sci_subsystem_t;

/* 6-stage feature/subsystem lifecycle per AGENTS.md Section 5.3 */
typedef enum {
    SCI_STATE_UNINIT   = 0, /* Belum diinisialisasi */
    SCI_STATE_INITING  = 1, /* Inisialisasi berjalan */
    SCI_STATE_READY    = 2, /* Inisialisasi berhasil */
    SCI_STATE_RUNNING  = 3, /* Fitur berjalan normal */
    SCI_STATE_DEGRADED = 4, /* Fitur mengalami masalah */
    SCI_STATE_FAILED   = 5  /* Fitur gagal atau dinonaktifkan */
} sci_sub_state_t;

#define SCI_LOG_RING_LINES 64
#define SCI_LOG_LINE_MAX   160

void sci_log_init(const char *log_path, sci_log_level_t min_level);
void sci_log_shutdown(void);
void sci_log_flush(void);
void sci_log_set_level(sci_log_level_t min_level);
void sci_log_set_frame(uint32_t frame);
void sci_log_write(sci_log_level_t level, sci_subsystem_t sub, const char *fmt, ...);

void sci_sub_set_state(sci_subsystem_t sub, sci_sub_state_t state, const char *note);
sci_sub_state_t sci_sub_get_state(sci_subsystem_t sub);
const char *sci_sub_name(sci_subsystem_t sub);
const char *sci_sub_state_name(sci_sub_state_t state);
const char *sci_sub_get_note(sci_subsystem_t sub);

int sci_log_get_recent(const char **out_lines, int max_lines);
void sci_log_get_counts(uint32_t *errors, uint32_t *warnings);
const char *sci_log_get_path(void);

#define LOG_ERR(sub, ...)   sci_log_write(SCI_LOG_ERROR, (sub), __VA_ARGS__)
#define LOG_WARN(sub, ...)  sci_log_write(SCI_LOG_WARN,  (sub), __VA_ARGS__)
#define LOG_INFO(sub, ...)  sci_log_write(SCI_LOG_INFO,  (sub), __VA_ARGS__)

#ifdef SCI_ENABLE_DEBUG_LOG
#define LOG_DBG(sub, ...)   sci_log_write(SCI_LOG_DEBUG, (sub), __VA_ARGS__)
#else
#define LOG_DBG(sub, ...)   ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* SCI_LOG_H */
