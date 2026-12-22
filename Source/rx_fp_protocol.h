/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef RX_FP_PROTOCOL_H
#define RX_FP_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct rx_fp_io {
    void *context;
    int (*select)(void *, int active);
    int (*exchange)(void *, uint8_t tx, uint8_t *rx, uint64_t absolute_deadline_us);
    uint64_t (*now_us)(void *);
    void (*delay_us)(void *, uint32_t);
};
struct rx_fp_info {
    uint32_t vendor, product, model, version, frame_bytes, pixel_format, template_bytes, template_version;
    uint32_t version_mask, image_offset;
    uint16_t width, height, bpp, errors, template_max, capture_types;
    uint8_t info_version, mask_known;
    uint16_t ec_result;
    int stage;
    uint32_t retries;
};
struct rx_fp_capabilities {
    uint32_t mode_versions, event_versions, observed_mode, retries;
    uint16_t last_ec_result;
    uint8_t have_mode_versions, have_event_versions, have_observed_mode;
};
enum rx_fp_error { RX_FP_OK=0, RX_FP_ARGUMENT=-1, RX_FP_IO=-2, RX_FP_TIME=-3, RX_FP_FRAME=-4,
    RX_FP_HEADER=-5, RX_FP_SIZE=-6, RX_FP_CHECKSUM=-7, RX_FP_EC=-8, RX_FP_ECHO=-9, RX_FP_CRS=-10,
    RX_FP_VERSION=-11, RX_FP_LAYOUT=-12 };
enum rx_fp_stage { RX_FP_HELLO=1, RX_FP_INFO=2, RX_FP_COMPLETE=3, RX_FP_VERSIONS=4 };
int rx_fp_identify(const struct rx_fp_io *io, struct rx_fp_info *info);
/* Read-only queries. No queued events are consumed. May return a partial result on error. */
int rx_fp_read_capabilities(const struct rx_fp_io *io, struct rx_fp_capabilities *caps);
/* ACPI source must be the full ASL path of the same SPI1 controller. */
int rx_fp_crs(const uint8_t *buf, size_t bytes, const char *parent, uint32_t *hz);
#ifdef __cplusplus
}
#endif
#endif
