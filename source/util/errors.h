#pragma once
#include "common.h"

// Custom app-level result codes (module "application").
#define R_SB(desc) MAKERESULT(RL_PERMANENT, RS_INTERNAL, RM_APPLICATION, desc)
#define R_SB_CANCELLED      R_SB(1)
#define R_SB_HTTP           R_SB(2)
#define R_SB_NO_MEMORY      R_SB(3)
#define R_SB_BAD_DATA       R_SB(4)
#define R_SB_IO             R_SB(5)
#define R_SB_SIZE_MISMATCH  R_SB(6)
#define R_SB_HASH_MISMATCH  R_SB(7)
#define R_SB_NOT_FOUND      R_SB(8)
#define R_SB_READ_ONLY      R_SB(9)
#define R_SB_NETWORK        R_SB(10)
#define R_SB_UNSUPPORTED    R_SB(11)
#define R_SB_EXTRACT        R_SB(12)
#define R_SB_NO_WIFI        R_SB(13)
#define R_SB_TLS            R_SB(14)

const char* result_explain(Result res);
void result_format(char* out, size_t n, Result res);
