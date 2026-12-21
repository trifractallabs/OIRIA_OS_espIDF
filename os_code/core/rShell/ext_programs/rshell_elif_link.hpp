#pragma once

#include <string>
#include <memory>
#include <vector>
#include <unordered_map>
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include "esp_elf.h"

// Dynamic app loading via ELF on the SD card.
// These ELFs execute native code in the firmware address space.
// FreeRTOS task separation is not a memory sandbox.
// Package caps are stored on the app at load and checked by require_capability.
// The symbol table is not filtered.
class RshellElifLoader {
public:
    static RshellElifLoader& instance();

    // When true, future loads should use a restricted host symbol set.
    // Currently informational; the ELF adapter does not filter.
    bool IS_sandboxed = false;

    // Bare ELF. Grants the old fullscreen window bits. The entry must
    // call oiria_attach with its create_app.
    std::shared_ptr<AppBase> load_from_sd(const std::string& path);

    /* Package image already in memory. caps are the ORP bits, including
       zero. They are the only capabilities the app gets. */
    std::shared_ptr<AppBase> load_image(const void* elf, size_t n,
                                        const std::string& name,
                                        uint32_t caps);

    std::shared_ptr<AppBase> load_package(const std::string& path,
                                          const std::string& name,
                                          uint32_t caps);

    bool unload_app(const std::string& name);
    bool is_app_loaded(const std::string& name) const;
    std::vector<std::string> get_loaded_apps() const;

    // Register a loaded app with the app manager. Not a system app:
    // open makes a text window if the package did not.
    bool register_loaded_app(const std::string& name, std::shared_ptr<AppBase> app, uint32_t caps);

private:
    RshellElifLoader() = default;
    ~RshellElifLoader() = default;

    struct LoadedApp {
        std::string name;
        std::shared_ptr<AppBase> app;
        esp_elf_t elf{};
        int elf_live = 0;
        size_t memory_used = 0;
        std::string elf_path;
    };

    std::unordered_map<std::string, LoadedApp> loaded_apps;

    bool read_file(const std::string& path, uint8_t** out, size_t* out_n);
};

// The app entry point that every ELF app must export, then pass to oiria_attach.
using AppFactoryFunc = std::shared_ptr<AppBase>(*)(const ApplicationConfig&);

/* ELF entry calls this once, with its create_app. The name and the caps
   are the package's, already set by the load that is in progress. */
extern "C" int oiria_attach(void* create_fn);