#pragma once
#include "common.h"
#include "net/dlqueue.h"

Result script_run(DlItem* it, const char* json);
void script_resolve_path(const char* in, char* out, size_t n);
