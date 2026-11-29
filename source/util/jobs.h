#pragma once
#include "common.h"

typedef void (*JobFn)(void* arg);

void jobs_init(void);
void jobs_exit(void);
// work() runs on a background worker, done() later runs on the main thread.
void jobs_submit(JobFn work, JobFn done, void* arg);
// Queue fn to run on the main thread at the start of the next frame.
void jobs_run_on_main(JobFn fn, void* arg);
void jobs_poll(void);
int jobs_pending(void);

// Thread helper that picks the best core (extra N3DS core when available).
Thread thread_spawn(ThreadFunc fn, void* arg, size_t stack, int prio, bool background_core);
