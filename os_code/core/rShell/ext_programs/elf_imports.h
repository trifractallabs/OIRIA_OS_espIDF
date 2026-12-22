#pragma once
/* Undefined ELF symbols must be host calls. See oiria_syms.inc.
   oiria_attach is allowed too. It is registered by the loader. */
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_OK when every undefined global or weak symbol is on the host list.
   ESP_ERR_NOT_SUPPORTED when one is not. The name is logged.
   A truncated ELF or an ELF with no symbol table is ESP_ERR_INVALID_SIZE. */
esp_err_t elf_imports_allowed(const uint8_t* elf, size_t n);

#ifdef __cplusplus
}
#endif
