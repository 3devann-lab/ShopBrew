#pragma once
#include "common.h"

u64 time_ms(void);

char* sb_strdup(const char* s);
void str_copy(char* dst, const char* src, size_t n);
bool str_icontains(const char* hay, const char* needle);
bool str_iends_with(const char* s, const char* suffix);
bool str_starts_with(const char* s, const char* prefix);
void str_trim(char* s);
void str_lower(char* s);
void format_size(char* out, size_t n, u64 bytes);
void format_eta(char* out, size_t n, u64 seconds);
void utf16_to_utf8_str(char* out, const u16* in, size_t out_size);
u32 str_hash(const char* s);

bool file_exists(const char* path);
bool dir_exists(const char* path);
s64 file_size(const char* path);
Result mkdirs(const char* path);
void* file_read_all(const char* path, size_t* out_size);
bool file_write_all(const char* path, const void* data, size_t size);
void path_parent(char* out, const char* path, size_t n);
const char* path_filename(const char* path);
void path_join(char* out, size_t n, const char* a, const char* b);
void url_filename(char* out, size_t n, const char* url);
bool delete_recursive(const char* path);

int version_compare(const char* a, const char* b);
