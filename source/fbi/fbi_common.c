#include "fbi/fbi_common.h"
#include "net/http.h"
#include "util/errors.h"
#include "util/util.h"

FS_MediaType fbi_title_destination(u64 tid) {
    u16 platform = (u16)(tid >> 48);
    u16 category = (u16)(tid >> 32);
    u8 variation = (u8)tid;
    // DSiWare, system titles, DLP children and system-variation apps go to NAND (same rule as FBI)
    return platform == 0x0003 || (platform == 0x0004 && ((category & 0x8011) != 0 || (category == 0x0000 && variation == 0x02)))
               ? MEDIATYPE_NAND
               : MEDIATYPE_SD;
}

static u32 rd32(const u8* p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
}

static u64 rd64be(const u8* p) {
    u64 v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | p[i];
    return v;
}

static const u32 s_sig_sizes[6] = {0x240, 0x140, 0x80, 0x240, 0x140, 0x80};

bool fbi_is_cia(const u8* d, size_t n) {
    return n >= 0x20 && rd32(d) == 0x2020;
}

bool fbi_is_ticket(const u8* d, size_t n) {
    return n >= 4 && d[0] == 0x00 && d[1] == 0x01 && d[2] == 0x00 && d[3] < 6;
}

static u32 align64(u32 v) {
    return (v + 0x3F) & ~0x3F;
}

Result fbi_cia_title_id(const u8* d, size_t n, u64* out) {
    if (!fbi_is_cia(d, n)) return R_SB_BAD_DATA;
    u32 off = align64(rd32(d)) + align64(rd32(d + 8)) + align64(rd32(d + 12));
    if (off + 4 > n) return R_SB_BAD_DATA;
    u8 sig = d[off + 3];
    if (sig >= 6) return R_SB_BAD_DATA;
    u32 pos = off + s_sig_sizes[sig] + 0x4C;
    if (pos + 8 > n) return R_SB_BAD_DATA;
    *out = rd64be(d + pos);
    return 0;
}

Result fbi_ticket_title_id(const u8* d, size_t n, u64* out) {
    if (!fbi_is_ticket(d, n)) return R_SB_BAD_DATA;
    u32 pos = s_sig_sizes[d[3]] + 0x9C;
    if (pos + 8 > n) return R_SB_BAD_DATA;
    *out = rd64be(d + pos);
    return 0;
}

bool smdh_valid(const Smdh* s) {
    return s && !memcmp(s->magic, "SMDH", 4);
}

void smdh_text(const Smdh* s, SmdhText* out) {
    memset(out, 0, sizeof(*out));
    u8 lang = CFG_LANGUAGE_EN;
    CFGU_GetSystemLanguage(&lang);
    const SmdhTitle* t = &s->titles[lang < 16 ? lang : 1];
    if (!t->short_desc[0]) t = &s->titles[CFG_LANGUAGE_EN];
    utf16_to_utf8_str(out->name, t->short_desc, sizeof(out->name));
    utf16_to_utf8_str(out->desc, t->long_desc, sizeof(out->desc));
    utf16_to_utf8_str(out->publisher, t->publisher, sizeof(out->publisher));
    for (char* p = out->desc; *p; p++)
        if (*p == '\n') *p = ' ';
}

static Result open_sd_file(const char* path, Handle* h) {
    // path is "sdmc:/..."; AM needs an FS handle
    const char* p = strchr(path, ':');
    p = p ? p + 1 : path;
    return FSUSER_OpenFileDirectly(h, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""), fsMakePath(PATH_ASCII, p), FS_OPEN_READ, 0);
}

Result fbi_cia_info(const char* path, CiaInfo* out) {
    memset(out, 0, sizeof(*out));
    Handle h;
    Result res = open_sd_file(path, &h);
    if (R_FAILED(res)) {
        // non-SD locations: parse header manually
        FILE* f = fopen(path, "rb");
        if (!f) return res;
        u8* buf = malloc(0x4000);
        size_t n = buf ? fread(buf, 1, 0x4000, f) : 0;
        fseek(f, 0, SEEK_END);
        out->size = ftell(f);
        fclose(f);
        res = buf ? fbi_cia_title_id(buf, n, &out->title_id) : R_SB_NO_MEMORY;
        free(buf);
        return res;
    }
    AM_TitleInfo ti;
    res = AM_GetCiaFileInfo(fbi_title_destination(0), &ti, h);
    if (R_SUCCEEDED(res)) {
        out->title_id = ti.titleID;
        out->version = ti.version;
        out->size = ti.size;
        AM_GetCiaRequiredSpace(&out->required, fbi_title_destination(ti.titleID), h);
        Smdh* smdh = malloc(sizeof(Smdh));
        if (smdh && R_SUCCEEDED(AM_GetCiaIcon(smdh, h)) && smdh_valid(smdh)) {
            out->smdh = smdh;
            out->has_smdh = true;
        } else {
            free(smdh);
        }
    }
    FSFILE_Close(h);
    return res;
}

Result fbi_ticket_info(const char* path, u64* title_id) {
    FILE* f = fopen(path, "rb");
    if (!f) return R_SB_NOT_FOUND;
    u8 buf[0x400];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    return fbi_ticket_title_id(buf, n, title_id);
}

bool fbi_3dsx_smdh(const char* path, Smdh* out) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    u8 hdr[0x2C];
    bool ok = false;
    if (fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr) && !memcmp(hdr, "3DSX", 4)) {
        u16 hsize = hdr[4] | hdr[5] << 8;
        if (hsize > 0x20) {
            u32 off = rd32(hdr + 0x20), size = rd32(hdr + 0x24);
            if (size >= sizeof(Smdh) && fseek(f, off, SEEK_SET) == 0 && fread(out, 1, sizeof(Smdh), f) == sizeof(Smdh))
                ok = smdh_valid(out);
        }
    }
    fclose(f);
    return ok;
}

Result fbi_title_smdh(u64 tid, FS_MediaType media, Smdh* out) {
    static const u32 file_path[5] = {0x00000000, 0x00000000, 0x00000002, 0x6E6F6369, 0x00000000};
    u32 arch_path[4] = {(u32)(tid & 0xFFFFFFFF), (u32)(tid >> 32), media, 0x00000000};
    FS_Path ap = {PATH_BINARY, sizeof(arch_path), arch_path};
    FS_Path fp = {PATH_BINARY, sizeof(file_path), file_path};
    Handle h;
    Result res = FSUSER_OpenFileDirectly(&h, ARCHIVE_SAVEDATA_AND_CONTENT, ap, fp, FS_OPEN_READ, 0);
    if (R_FAILED(res)) return res;
    u32 rd = 0;
    res = FSFILE_Read(h, &rd, 0, out, sizeof(Smdh));
    FSFILE_Close(h);
    if (R_SUCCEEDED(res) && (rd != sizeof(Smdh) || !smdh_valid(out))) res = R_SB_BAD_DATA;
    return res;
}

Result fbi_launch_title(u64 tid, FS_MediaType media) {
    Result res = APT_PrepareToDoApplicationJump(0, tid, media);
    if (R_FAILED(res)) return res;
    u8 param[0x300] = {0};
    u8 hmac[0x20] = {0};
    return APT_DoApplicationJump(param, sizeof(param), hmac);
}

// Rosalina's homebrew loader service, used by hbmenu to chainload a .3dsx.
static Result hbldr_set_target(Handle h, const char* path) {
    u32 len = strlen(path) + 1;
    u32* cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(2, 0, 2);
    cmd[1] = IPC_Desc_StaticBuffer(len, 0);
    cmd[2] = (u32)path;
    Result res = svcSendSyncRequest(h);
    return R_SUCCEEDED(res) ? (Result)cmd[1] : res;
}

static Result hbldr_set_argv(Handle h, const void* buf, u32 size) {
    u32* cmd = getThreadCommandBuffer();
    cmd[0] = IPC_MakeHeader(3, 0, 2);
    cmd[1] = IPC_Desc_StaticBuffer(size, 1);
    cmd[2] = (u32)buf;
    Result res = svcSendSyncRequest(h);
    return R_SUCCEEDED(res) ? (Result)cmd[1] : res;
}

bool fbi_hbldr_available(void) {
    if (!envIsHomebrew()) return false;
    Handle h;
    if (R_FAILED(svcConnectToPort(&h, "hb:ldr"))) return false;
    svcCloseHandle(h);
    return true;
}

Result fbi_launch_3dsx(const char* path) {
    if (!envIsHomebrew()) return R_SB_UNSUPPORTED;
    Handle h;
    Result res = svcConnectToPort(&h, "hb:ldr");
    if (R_FAILED(res)) return res;
    const char* p = strchr(path, ':');
    p = p ? p + 1 : path;
    res = hbldr_set_target(h, p);
    if (R_SUCCEEDED(res)) {
        // argv blob: u32 argc followed by NUL-separated args
        char argv[0x400] = {0};
        u32 argc = 1;
        memcpy(argv, &argc, 4);
        snprintf(argv + 4, sizeof(argv) - 4, "sdmc:%s", p);
        res = hbldr_set_argv(h, argv, sizeof(argv));
    }
    svcCloseHandle(h);
    if (R_FAILED(res)) return res;
    // exiting back into hbmenu's process makes Rosalina load the new target
    aptSetChainloaderToSelf();
    g_running = false;
    return 0;
}

static Result sv_path(u64 tid, char* out, size_t n) {
    mkdirs(APP_DIR "/securevalue");
    snprintf(out, n, APP_DIR "/securevalue/%016llX.dat", tid);
    return 0;
}

Result fbi_secure_value_export(u64 tid) {
    bool exists = false;
    u64 value = 0;
    Result res = FSUSER_GetSaveDataSecureValue(&exists, &value, SECUREVALUE_SLOT_SD, (u32)((tid >> 8) & 0xFFFFF), (u8)(tid & 0xFF));
    if (R_FAILED(res)) return res;
    if (!exists) return R_SB_NOT_FOUND;
    char path[128];
    sv_path(tid, path, sizeof(path));
    return file_write_all(path, &value, sizeof(value)) ? 0 : R_SB_IO;
}

Result fbi_secure_value_import(u64 tid) {
    char path[128];
    sv_path(tid, path, sizeof(path));
    size_t n = 0;
    u64* v = file_read_all(path, &n);
    if (!v) {
        // also accept FBI's export location
        snprintf(path, sizeof(path), "sdmc:/fbi/securevalue/%016llX.dat", tid);
        v = file_read_all(path, &n);
    }
    if (!v) return R_SB_NOT_FOUND;
    Result res = n >= 8 ? FSUSER_SetSaveDataSecureValue(*v, SECUREVALUE_SLOT_SD, (u32)((tid >> 8) & 0xFFFFF), (u8)(tid & 0xFF)) : R_SB_BAD_DATA;
    free(v);
    return res;
}

Result fbi_secure_value_delete(u64 tid) {
    u64 param = ((u64)SECUREVALUE_SLOT_SD << 32) | (tid & 0xFFFFFFF);
    u8 out = 0;
    return FSUSER_ControlSecureSave(SECURESAVE_ACTION_DELETE, &param, sizeof(param), &out, sizeof(out));
}

static Result fsuser_add_seed(u64 tid, const void* seed) {
    u32* cmd = getThreadCommandBuffer();
    cmd[0] = 0x087A0180;
    cmd[1] = (u32)(tid & 0xFFFFFFFF);
    cmd[2] = (u32)(tid >> 32);
    memcpy(&cmd[3], seed, 16);
    Result res = svcSendSyncRequest(*fsGetSessionHandle());
    return R_SUCCEEDED(res) ? (Result)cmd[1] : res;
}

Result fbi_import_seed(u64 tid) {
    char path[128];
    u8 seed[16];
    const char* dirs[] = {APP_DIR "/seed", "sdmc:/fbi/seed"};
    for (size_t i = 0; i < ARRAY_LEN(dirs); i++) {
        snprintf(path, sizeof(path), "%s/%016llX.dat", dirs[i], tid);
        size_t n = 0;
        u8* d = file_read_all(path, &n);
        if (d && n >= 16) {
            memcpy(seed, d, 16);
            free(d);
            return fsuser_add_seed(tid, seed);
        }
        free(d);
    }
    static const char* regions[] = {"JP", "US", "GB", "GB", "HK", "KR", "TW"};
    u8 region = CFG_REGION_USA;
    CFGU_SecureInfoGetRegion(&region);
    if (region >= ARRAY_LEN(regions)) region = 1;
    char url[160];
    snprintf(url, sizeof(url), "https://kagiya-ctr.cdn.nintendo.net/title/0x%016llX/ext_key?country=%s", tid, regions[region]);
    char* buf = NULL;
    size_t n = 0;
    Result res = http_get_buffer(url, &buf, &n, 64, NULL);
    if (R_FAILED(res)) return res;
    if (n != 16) {
        free(buf);
        return R_SB_BAD_DATA;
    }
    memcpy(seed, buf, 16);
    free(buf);
    return fsuser_add_seed(tid, seed);
}

Result fbi_free_space(FS_SystemMediaType media, u64* free_bytes, u64* total_bytes) {
    FS_ArchiveResource r;
    Result res = FSUSER_GetArchiveResource(&r, media);
    if (R_FAILED(res)) return res;
    *free_bytes = (u64)r.clusterSize * r.freeClusters;
    *total_bytes = (u64)r.clusterSize * r.totalClusters;
    return 0;
}
