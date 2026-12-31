/* os_support_custom.h for PebbleOS */
#ifndef OS_SUPPORT_CUSTOM_H
#define OS_SUPPORT_CUSTOM_H

#include <stddef.h>
#include <stdint.h>

#include <pbl/kernel/malloc.h>

/* Override memory allocation functions to use the kernel heap, or the app's in an unprivileged app:
 * the JavaScript engine encodes in there */
#ifdef CONFIG_MODDABLE_XS
#include <pbl/kernel/syscall.h>

#include <pebble/applib/applib_malloc.h>

static inline void *speex_alloc(int size) {
  return pbl_is_user_context() ? applib_zalloc((size_t)size) : pbl_zalloc_check((size_t)size);
}
static inline void *speex_realloc(void *ptr, int size) {
  return pbl_is_user_context() ? applib_realloc(ptr, (size_t)size) : pbl_realloc(ptr, (size_t)size);
}
static inline void speex_free(void *ptr) {
  if (pbl_is_user_context()) {
    applib_free(ptr);
  } else {
    pbl_free(ptr);
  }
}
#else
static inline void *speex_alloc(int size) {
  return pbl_zalloc_check((size_t)size);
}
static inline void *speex_realloc(void *ptr, int size) {
  return pbl_realloc(ptr, (size_t)size);
}
static inline void speex_free(void *ptr) {
  pbl_free(ptr);
}
#endif
static inline void *speex_alloc_scratch(int size) {
  return speex_alloc(size);
}
static inline void speex_free_scratch(void *ptr) {
  speex_free(ptr);
}

/* Override debug/warning functions to be no-ops for embedded system */
static inline void _speex_fatal(const char *str, const char *file, int line) {
  (void)str;
  (void)file;
  (void)line;
}
static inline void speex_warning(const char *str) {
  (void)str;
}
static inline void speex_warning_int(const char *str, int val) {
  (void)str;
  (void)val;
}
static inline void speex_notify(const char *str) {
  (void)str;
}

#endif /* OS_SUPPORT_CUSTOM_H */
