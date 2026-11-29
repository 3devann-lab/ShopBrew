#pragma once
#include "common.h"

typedef struct {
    u16 short_desc[0x40];
    u16 long_desc[0x80];
    u16 publisher[0x40];
} SmdhTitle;

typedef struct {
    char magic[4];
    u16 version;
    u16 reserved1;
    SmdhTitle titles[0x10];
    u8 ratings[0x10];
    u32 region;
    u32 match_maker_id;
    u64 match_maker_bit_id;
    u32 flags;
    u16 eula_version;
    u16 reserved;
    u32 optimal_bnr_frame;
    u32 streetpass_id;
    u64 reserved2;
    u16 small_icon[0x240];
    u16 large_icon[0x900];
} Smdh;

typedef struct {
    char name[128];
    char desc[256];
    char publisher[128];
} SmdhText;

FS_MediaType fbi_title_destination(u64 title_id);
bool fbi_is_cia(const u8* data, size_t n);
bool fbi_is_ticket(const u8* data, size_t n);
Result fbi_cia_title_id(const u8* data, size_t n, u64* out);
Result fbi_ticket_title_id(const u8* data, size_t n, u64* out);
bool smdh_valid(const Smdh* s);
void smdh_text(const Smdh* s, SmdhText* out);

typedef struct {
    u64 title_id;
    u16 version;
    u64 size;
    u64 required;
    bool has_smdh;
    Smdh* smdh;  // malloc'd when has_smdh
} CiaInfo;

Result fbi_cia_info(const char* path, CiaInfo* out);
Result fbi_ticket_info(const char* path, u64* title_id);
bool fbi_3dsx_smdh(const char* path, Smdh* out);

Result fbi_title_smdh(u64 title_id, FS_MediaType media, Smdh* out);
Result fbi_launch_title(u64 title_id, FS_MediaType media);
Result fbi_launch_3dsx(const char* path);
bool fbi_hbldr_available(void);

Result fbi_secure_value_export(u64 title_id);
Result fbi_secure_value_import(u64 title_id);
Result fbi_secure_value_delete(u64 title_id);
Result fbi_import_seed(u64 title_id);

Result fbi_free_space(FS_SystemMediaType media, u64* free_bytes, u64* total_bytes);
