#include "util/jobs.h"

typedef struct Job {
    JobFn work, done;
    void* arg;
    struct Job* next;
} Job;

#define WORKERS 2

static LightLock s_lock;
static LightSemaphore s_sem;
static Job *s_head, *s_tail;
static Job *s_done_head, *s_done_tail;
static Thread s_threads[WORKERS];
static volatile bool s_quit;
static volatile int s_pending;

static void push(Job** head, Job** tail, Job* j) {
    j->next = NULL;
    if (*tail) (*tail)->next = j;
    else *head = j;
    *tail = j;
}

static Job* pop(Job** head, Job** tail) {
    Job* j = *head;
    if (j) {
        *head = j->next;
        if (!*head) *tail = NULL;
    }
    return j;
}

static void worker(void* unused) {
    while (true) {
        LightSemaphore_Acquire(&s_sem, 1);
        if (s_quit) break;
        LightLock_Lock(&s_lock);
        Job* j = pop(&s_head, &s_tail);
        LightLock_Unlock(&s_lock);
        if (!j) continue;
        if (j->work) j->work(j->arg);
        LightLock_Lock(&s_lock);
        push(&s_done_head, &s_done_tail, j);
        LightLock_Unlock(&s_lock);
    }
}

Thread thread_spawn(ThreadFunc fn, void* arg, size_t stack, int prio, bool background_core) {
    int core = 0;
    if (background_core) core = g_is_new3ds ? 2 : 1;
    Thread t = threadCreate(fn, arg, stack, prio, core, false);
    if (!t && core != 0) t = threadCreate(fn, arg, stack, prio, 0, false);
    if (!t) t = threadCreate(fn, arg, stack, prio, -2, false);
    return t;
}

void jobs_init(void) {
    LightLock_Init(&s_lock);
    LightSemaphore_Init(&s_sem, 0, 1000);
    s_quit = false;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // worker 0 shares core 0 at lower priority (only runs while the GPU waits for vblank),
    // worker 1 lives on the background core.
    s_threads[0] = thread_spawn(worker, NULL, 0x10000, prio + 1, false);
    s_threads[1] = thread_spawn(worker, NULL, 0x10000, prio + 1, true);
}

void jobs_exit(void) {
    s_quit = true;
    LightSemaphore_Release(&s_sem, WORKERS);
    for (int i = 0; i < WORKERS; i++) {
        if (s_threads[i]) {
            threadJoin(s_threads[i], 3000000000ULL);
            threadFree(s_threads[i]);
        }
    }
}

void jobs_submit(JobFn work, JobFn done, void* arg) {
    Job* j = calloc(1, sizeof(Job));
    if (!j) return;
    j->work = work;
    j->done = done;
    j->arg = arg;
    LightLock_Lock(&s_lock);
    push(&s_head, &s_tail, j);
    s_pending++;
    LightLock_Unlock(&s_lock);
    LightSemaphore_Release(&s_sem, 1);
}

void jobs_run_on_main(JobFn fn, void* arg) {
    Job* j = calloc(1, sizeof(Job));
    if (!j) return;
    j->done = fn;
    j->arg = arg;
    LightLock_Lock(&s_lock);
    push(&s_done_head, &s_done_tail, j);
    s_pending++;
    LightLock_Unlock(&s_lock);
}

void jobs_poll(void) {
    // bounded so a burst of completions can't stall a frame
    for (int i = 0; i < 16; i++) {
        LightLock_Lock(&s_lock);
        Job* j = pop(&s_done_head, &s_done_tail);
        if (j) s_pending--;
        LightLock_Unlock(&s_lock);
        if (!j) break;
        if (j->done) j->done(j->arg);
        free(j);
    }
}

int jobs_pending(void) {
    return s_pending;
}
