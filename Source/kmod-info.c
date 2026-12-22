/* SPDX-License-Identifier: BSD-3-Clause */
#include <mach/mach_types.h>
#include <mach/kmod.h>
extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
#define REDRIX_KMOD(id, ver) KMOD_EXPLICIT_DECL(id, ver, _start, _stop)
__attribute__((visibility("default"))) REDRIX_KMOD(REDRIX_BUNDLE_ID, REDRIX_BUNDLE_VERSION)
kmod_start_func_t *_realmain = 0;
kmod_stop_func_t *_antimain = 0;
__attribute__((visibility("default"))) int _kext_apple_cc = __APPLE_CC__;
