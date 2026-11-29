#pragma once
#include "common.h"

// Mounts an FS archive as a stdio device and returns its prefix ("name:"), or NULL.
const char* fbi_mount(FS_ArchiveID id, FS_Path path, const char* fixed_name, Result* res);
void fbi_unmount_all(void);
bool fbi_path_is_mounted(const char* path);
// Commits save archives after writes (no-op for others).
void fbi_commit(const char* path);

typedef bool (*FsProgress)(void* user, const char* current, u64 done, u64 total);
Result fbi_copy(const char* src, const char* dst_dir, FsProgress cb, void* user);
Result fbi_delete(const char* path, FsProgress cb, void* user);
u64 fbi_tree_size(const char* path, int* files);
