#pragma once
/* Host symbols an ELF may call. host_syms_register hands the C ones
   to elf_loader. oiria_attach is registered from the loader, because
   it builds an AppBase. */
#ifdef __cplusplus
extern "C" {
#endif

void oiria_log(const char* msg);
int oiria_hw_present(const char* name);
int host_syms_register(void);
void* host_sym_find(const char* name);

#ifdef __cplusplus
}
#endif
