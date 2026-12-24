#include "fs_manager.h"
#include "fs_ext4.h"
#include "fs_ntfs.h"
#include "fs_reformat.h"
#include "fs_query.h"
#include "fs_http.h"
#include "fs_sys.h"
#include "fs_sync.h"
#include "hardware/drivers/sd_card/ofv_mode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* One reply buffer. Callers outside this directory do not see a backend. */
static void add(char* out, size_t cap, size_t* used, const char* s)
{
    size_t n;
    if (!out || !s || *used + 1 >= cap) return;
    n = strlen(s);
    if (n >= cap - *used) n = cap - *used - 1;
    memcpy(out + *used, s, n);
    *used += n;
    out[*used] = 0;
}

int fs_command(const char* line, char* out, size_t cap)
{
    const char* p;
    size_t used = 0;
    fs_volume_t* vol;
    if (out && cap) out[0] = 0;
    if (!line || strncasecmp(line, "/fs", 3) != 0) return 0;
    p = line + 3;
    while (*p == ' ') p++;
    vol = fs_get_last_volume();

    if (strncasecmp(p, "list", 4) == 0 || *p == 0) {
        char buf[768];
        if (!vol) { add(out, cap, &used, "fs: no card scanned\r\n"); return 1; }
        fs_list(vol, buf, sizeof(buf));
        add(out, cap, &used, buf);
        add(out, cap, &used, "\r\n");
    } else if (strncasecmp(p, "ext4", 4) == 0) {
        if (!vol) { add(out, cap, &used, "fs: no card scanned\r\n"); return 1; }
        for (int i = 0; i < vol->table.count; ++i) {
            if (vol->table.parts[i].fs != FS_EXT4) continue;
            fs_ext4_info_t info;
            char linebuf[128];
            fs_ext4_read_super(vol, &vol->table.parts[i], &info);
            snprintf(linebuf, sizeof(linebuf),
                     "ext4 part %d state=%s blocks=%u label=%.16s\r\n",
                     i, fs_ext4_state_name(info.state), info.block_count, info.label);
            add(out, cap, &used, linebuf);
            fs_ext4_dir_t dir;
            if (fs_ext4_list_root(vol, &vol->table.parts[i], &dir) == ESP_OK) {
                for (int e = 0; e < dir.count; ++e) {
                    snprintf(linebuf, sizeof(linebuf), "  %s\r\n", dir.entries[e].name);
                    add(out, cap, &used, linebuf);
                }
            }
        }
    } else if (strncasecmp(p, "mount", 5) == 0) {
        const char* t = p + 5;
        esp_err_t e;
        while (*t == ' ') t++;
        e = fs_mount(vol, *t ? t : "sd");
        add(out, cap, &used, e == ESP_OK ? "fs: mounted\r\n" : "fs: mount failed\r\n");
    } else if (strncasecmp(p, "eject", 5) == 0) {
        const char* t = p + 5;
        esp_err_t e;
        while (*t == ' ') t++;
        e = fs_eject(vol, *t ? t : "sd");
        add(out, cap, &used, e == ESP_OK ? "fs: ejected\r\n" : "fs: eject failed\r\n");
    } else if (strncasecmp(p, "expose", 6) == 0) {
        esp_err_t e = fs_expose();
        add(out, cap, &used, e == ESP_OK ? "fs: card on USB\r\n" : "fs: expose failed\r\n");
    } else if (strncasecmp(p, "reformat", 8) == 0) {
        const char* t = p + 8;
        fs_type_t to = FS_FAT32;
        esp_err_t e;
        while (*t == ' ') t++;
        if (strncasecmp(t, "fat16", 5) == 0) to = FS_FAT16;
        else if (strncasecmp(t, "fat12", 5) == 0) to = FS_FAT12;
        e = fs_reformat_wipe("sd", to);
        add(out, cap, &used, e == ESP_OK ? "fs: reformat done\r\n" : "fs: reformat failed\r\n");
    } else if (strncasecmp(p, "query", 5) == 0) {
        const char* t = p + 5;
        OFV_Mode mode = OFV_COUNT;
        uint32_t tags = 0;
        const char* name = NULL;
        fs_query_hit_t hits[16];
        int n;
        while (*t == ' ') t++;
        if (strncasecmp(t, "type:", 5) == 0) {
            t += 5;
            if (strncasecmp(t, "img", 3) == 0) mode = OFV_IMG;
            else if (strncasecmp(t, "txt", 3) == 0) mode = OFV_TXT;
            else if (strncasecmp(t, "audio", 5) == 0) mode = OFV_AUDIO;
            else if (strncasecmp(t, "video", 5) == 0) mode = OFV_VIDEO;
        } else if (strncasecmp(t, "tag:", 4) == 0) {
            t += 4;
            if (strncasecmp(t, "sensitive", 9) == 0) tags = fsattr_sensitive;
            else if (strncasecmp(t, "system", 6) == 0) tags = fsattr_system;
            else if (strncasecmp(t, "heavy", 5) == 0) tags = fsattr_heavy;
            else if (strncasecmp(t, "code", 4) == 0) tags = fsattr_code;
        } else if (*t) {
            name = t;
        }
        n = fs_query("/sdcard", name, mode, tags, hits, 16);
        if (n == 0) add(out, cap, &used, "fs: no matches\r\n");
        for (int i = 0; i < n; ++i) {
            char linebuf[200];
            snprintf(linebuf, sizeof(linebuf), "%s\r\n", hits[i].path);
            add(out, cap, &used, linebuf);
        }
    } else if (strncasecmp(p, "get", 3) == 0) {
        const char* t = p + 3;
        const char* sp;
        while (*t == ' ') t++;
        sp = strchr(t, ' ');
        if (!sp) add(out, cap, &used, "err: /fs get <url> <path>\r\n");
        else {
            char url[160];
            int ulen = (int)(sp - t);
            const char* dest;
            esp_err_t e;
            if (ulen > 159) ulen = 159;
            memcpy(url, t, (size_t)ulen);
            url[ulen] = 0;
            dest = sp + 1;
            while (*dest == ' ') dest++;
            e = fs_http_get(url, dest);
            add(out, cap, &used, e == ESP_OK ? "fs: got\r\n" : "fs: get failed\r\n");
        }
    } else if (strncasecmp(p, "ntfs", 4) == 0) {
        if (!fs_ntfs_mounted()) add(out, cap, &used, "fs: ntfs not mounted\r\n");
        else {
            ntfs_dir_t dir;
            if (fs_ntfs_list_root(&dir) != ESP_OK) add(out, cap, &used, "fs: ntfs list failed\r\n");
            else for (int i = 0; i < dir.count; ++i) {
                char linebuf[96];
                snprintf(linebuf, sizeof(linebuf), "%s %llu\r\n",
                         dir.entries[i].name, (unsigned long long)dir.entries[i].size);
                add(out, cap, &used, linebuf);
            }
        }
    } else if (strncasecmp(p, "push", 4) == 0) {
        const char *t = p + 4;
        char path[160];
        const char *sp;
        unsigned long sz;
        int nlen;
        esp_err_t e;
        while (*t == ' ') t++;
        sp = strrchr(t, ' ');
        if (!sp) add(out, cap, &used, "err: /fs push <path> <size>\r\n");
        else {
            nlen = (int)(sp - t);
            if (nlen > 159) nlen = 159;
            memcpy(path, t, (size_t)nlen);
            path[nlen] = 0;
            sz = strtoul(sp + 1, NULL, 10);
            e = fs_sync_begin(path, (size_t)sz);
            if (e == ESP_OK)
                add(out, cap, &used, sz ? "fs: ready\r\n" : "fs: done\r\n");
            else if (e == ESP_ERR_INVALID_SIZE)
                add(out, cap, &used, "fs: too big, use /fs expose\r\n");
            else
                add(out, cap, &used, "fs: push failed\r\n");
        }
    } else if (strncasecmp(p, "pull", 4) == 0) {
        const char *t = p + 4;
        esp_err_t e;
        while (*t == ' ') t++;
        e = fs_sync_pull(t);
        if (e == ESP_ERR_NOT_SUPPORTED)
            add(out, cap, &used, "fs: pull needs the notify link\r\n");
        else if (e == ESP_ERR_INVALID_SIZE)
            add(out, cap, &used, "fs: too big, use /fs expose\r\n");
        else if (e != ESP_OK)
            add(out, cap, &used, "fs: pull failed\r\n");
    } else if (strncasecmp(p, "sys", 3) == 0) {
        add(out, cap, &used, fs_sys_mounted() ? "fs: /sys mounted\r\n" : "fs: /sys absent\r\n");
    } else {
        add(out, cap, &used, "err: /fs list|ext4|mount|eject|expose|push|pull|reformat|query|get|ntfs|sys\r\n");
    }
    return 1;
}
