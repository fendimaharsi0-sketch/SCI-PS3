/* Minimal standalone MAME compatibility shim for fm.c and ymdeltat.c (YM2610 only) */
#ifndef SCI_SNDINTRF_SHIM_H
#define SCI_SNDINTRF_SHIM_H

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef HAS_YM2203
#define HAS_YM2203  0
#endif
#ifndef HAS_YM2608
#define HAS_YM2608  0
#endif
#ifndef HAS_YM2610
#define HAS_YM2610  1
#endif
#ifndef HAS_YM2610B
#define HAS_YM2610B 0
#endif
#ifndef HAS_YM2612
#define HAS_YM2612  0
#endif
#ifndef HAS_YM3438
#define HAS_YM3438  0
#endif

#ifndef BUILD_Y8950
#define BUILD_Y8950 0
#endif

#define HAS_YM2610_ONLY 1

typedef uint8_t  UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef int8_t   INT8;
typedef int16_t  INT16;
typedef int32_t  INT32;
typedef int16_t  stream_sample_t;

#ifndef INLINE
#define INLINE static inline
#endif

#define BUILD_MAME 1

typedef struct _running_machine running_machine;
typedef struct _device_config {
    running_machine *machine;
    const char *tag;
    int clock;
} device_config;

typedef struct _attotime {
    int64_t seconds;
    int64_t attoseconds;
} attotime;

static const attotime attotime_zero = { 0, 0 };

static inline attotime timer_get_time(running_machine *m) { (void)m; return attotime_zero; }
static inline attotime attotime_add(attotime a, attotime b) { (void)b; return a; }
static inline int attotime_compare(attotime a, attotime b) { (void)a; (void)b; return 0; }
static inline attotime attotime_mul(attotime a, uint32_t i) { (void)i; return a; }
#define ATTOTIME_IN_HZ(hz) attotime_zero

#define auto_alloc_clear(m, t) ((t *)calloc(1, sizeof(t)))
#define auto_free(m, p) free(p)

#define state_save_register_device_item(d, i, v) ((void)0)
#define state_save_register_device_item_array(d, i, v) ((void)0)
#define state_save_register_device_item_2d_array(d, i, v) ((void)0)
#define state_save_register_device_item_pointer(d, i, v, s) ((void)0)

#ifndef logerror
static inline void logerror(const char *fmt, ...) { (void)fmt; }
#endif

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

#endif /* SCI_SNDINTRF_SHIM_H */
