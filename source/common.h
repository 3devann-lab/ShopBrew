#pragma once

#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>

#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#ifndef APP_VERSION
#define APP_VERSION "0.0.0"
#endif
#ifndef GITHUB_REPO
#define GITHUB_REPO "3devann-lab/ShopBrew"
#endif

#define APP_DIR      "sdmc:/3ds/ShopBrew"
#define STORES_DIR   APP_DIR "/stores"
#define CACHE_DIR    APP_DIR "/cache"
#define THEME_DIR    APP_DIR "/theme"
#define TEMP_DIR     APP_DIR "/tmp"

#define TOP_W 400
#define BOT_W 320
#define SCR_H 240

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))

extern bool g_is_new3ds;
extern bool g_is_cia;
extern bool g_running;
extern char g_self_path[256];
