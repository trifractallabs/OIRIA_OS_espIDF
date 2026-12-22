#include "elf_imports.h"
#include "esp_log.h"
#include <string.h>

/* ELF32, little-endian. The offsets are the spec, not a config. */
#define ELF_CLASS_32  1
#define ELF_DATA_LSB  1
#define SHT_SYMTAB    2
#define SHT_DYNSYM    11
#define SHN_UNDEF     0
#define STB_GLOBAL    1
#define STB_WEAK      2
#define SYM_REC       16
#define SHDR_REC      40
/* A package image is not a kernel. More sections than this is refused. */
#define ELF_SHNUM_MAX 512

static const char* TAG = "elfimp";

static const char* const k_allowed[] = {
#define OIRIA_SYM(name) #name,
#include "oiria_syms.inc"
#undef OIRIA_SYM
    "oiria_attach"
};

static uint16_t rd16(const uint8_t* p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int in_range(size_t n, uint32_t off, uint32_t len)
{
    return off <= n && len <= n - off;
}

static int allowed(const char* name)
{
    for (size_t i = 0; i < sizeof(k_allowed) / sizeof(k_allowed[0]); ++i)
        if (strcmp(k_allowed[i], name) == 0) return 1;
    return 0;
}

/* The name must end inside the string table. Returns the C string, or NULL. */
static const char* sym_name(const uint8_t* elf, uint32_t stroff, uint32_t strsz, uint32_t name)
{
    size_t i;
    if (name >= strsz) return NULL;
    for (i = name; i < strsz; ++i)
        if (elf[stroff + i] == 0) return (const char*)(elf + stroff + name);
    return NULL;
}

static esp_err_t one_table(const uint8_t* elf, size_t n, const uint8_t* sh,
                           uint32_t shoff, uint16_t shentsize, uint16_t shnum, int* bad)
{
    uint32_t off = rd32(sh + 16);
    uint32_t size = rd32(sh + 20);
    uint32_t link = rd32(sh + 24);
    uint32_t entsize = rd32(sh + 36);
    const uint8_t* strsh;
    uint32_t stroff, strsz, count, s;
    if (entsize == 0) entsize = SYM_REC;
    if (entsize < SYM_REC || link >= shnum) return ESP_ERR_INVALID_SIZE;
    if (!in_range(n, off, size)) return ESP_ERR_INVALID_SIZE;
    strsh = elf + shoff + (size_t)link * shentsize;
    stroff = rd32(strsh + 16);
    strsz = rd32(strsh + 20);
    if (!in_range(n, stroff, strsz)) return ESP_ERR_INVALID_SIZE;
    count = size / entsize;
    for (s = 0; s < count; ++s) {
        const uint8_t* sym = elf + off + (size_t)s * entsize;
        uint32_t name = rd32(sym);
        unsigned bind = sym[12] >> 4;
        uint16_t shndx = rd16(sym + 14);
        const char* nm;
        if (shndx != SHN_UNDEF || name == 0) continue;
        if (bind != STB_GLOBAL && bind != STB_WEAK) continue;
        nm = sym_name(elf, stroff, strsz, name);
        if (!nm) return ESP_ERR_INVALID_SIZE;
        if (!allowed(nm)) {
            ESP_LOGE(TAG, "import not in host list: %s", nm);
            *bad = 1;
        }
    }
    return ESP_OK;
}

esp_err_t elf_imports_allowed(const uint8_t* elf, size_t n)
{
    uint32_t shoff;
    uint16_t shentsize, shnum;
    int bad = 0;
    int saw = 0;
    uint16_t i;
    if (!elf) return ESP_ERR_INVALID_ARG;
    if (n < 52 || elf[0] != 0x7f || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F')
        return ESP_ERR_INVALID_SIZE;
    if (elf[4] != ELF_CLASS_32 || elf[5] != ELF_DATA_LSB) return ESP_ERR_INVALID_SIZE;
    shoff = rd32(elf + 32);
    shentsize = rd16(elf + 46);
    shnum = rd16(elf + 48);
    if (shentsize < SHDR_REC || shoff == 0) return ESP_ERR_INVALID_SIZE;
    /* e_shnum is 0 when the real count is sh_size of section 0. */
    if (shnum == 0) {
        uint32_t real;
        if (!in_range(n, shoff, shentsize)) return ESP_ERR_INVALID_SIZE;
        real = rd32(elf + shoff + 20);
        if (real == 0 || real > ELF_SHNUM_MAX) return ESP_ERR_INVALID_SIZE;
        shnum = (uint16_t)real;
    } else if (shnum > ELF_SHNUM_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    if ((uint64_t)shoff + (uint64_t)shentsize * shnum > n) return ESP_ERR_INVALID_SIZE;
    for (i = 0; i < shnum; ++i) {
        const uint8_t* sh = elf + shoff + (size_t)i * shentsize;
        uint32_t type = rd32(sh + 4);
        esp_err_t e;
        if (type != SHT_SYMTAB && type != SHT_DYNSYM) continue;
        saw = 1;
        e = one_table(elf, n, sh, shoff, shentsize, shnum, &bad);
        if (e != ESP_OK) return e;
    }
    if (!saw) {
        ESP_LOGE(TAG, "elf has no symbol table");
        return ESP_ERR_INVALID_SIZE;
    }
    return bad ? ESP_ERR_NOT_SUPPORTED : ESP_OK;
}
