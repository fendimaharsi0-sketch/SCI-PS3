#ifndef SCI_ZIP_H
#define SCI_ZIP_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char     name[128];
    uint32_t crc32;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint16_t method;
    uint32_t local_offset;
} sci_zip_entry_t;

typedef struct {
    uint8_t         *file_data;
    size_t           file_size;
    sci_zip_entry_t *entries;
    int              count;
} sci_zip_t;

uint32_t sci_crc32(const void *data, size_t len);
int sci_zip_open(sci_zip_t *z, const char *path);
void sci_zip_close(sci_zip_t *z);
int sci_zip_find_by_crc(const sci_zip_t *z, uint32_t crc, uint32_t expected_size);
int sci_zip_find_by_name(const sci_zip_t *z, const char *name);
int sci_zip_extract(const sci_zip_t *z, int index, uint8_t *dst, size_t dst_size);

#ifdef __cplusplus
}
#endif

#endif /* SCI_ZIP_H */
