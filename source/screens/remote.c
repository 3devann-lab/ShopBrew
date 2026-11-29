// Remote install: install from URL, QR code scanner and FBI-protocol network receiver.
#include "screens/screens.h"
#include "audio/audio.h"
#include "net/dlqueue.h"
#include "net/http.h"
#include "theme/theme.h"
#include "ui/dialog.h"
#include "ui/gfx.h"
#include "ui/input.h"
#include "ui/kbd.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "util/errors.h"
#include "util/jobs.h"
#include "util/texcache.h"
#include "util/util.h"
#include "quirc/quirc.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#define MAX_URLS 32

static int split_urls(const char* text, char urls[][512], int max) {
    int n = 0;
    const char* p = text;
    while (*p && n < max) {
        while (*p && (*p == '\n' || *p == '\r' || *p == ' ' || *p == '\t')) p++;
        const char* e = p;
        while (*e && *e != '\n' && *e != '\r' && *e != ' ' && *e != '\t') e++;
        size_t l = e - p;
        if (l > 0 && l < 512) {
            memcpy(urls[n], p, l);
            urls[n][l] = 0;
            if (str_starts_with(urls[n], "http://") || str_starts_with(urls[n], "https://")) n++;
        }
        p = e;
    }
    return n;
}

static char s_pending_urls[MAX_URLS][512];
static int s_pending_count;

static void queue_pending(u32 batch) {
    for (int i = 0; i < s_pending_count; i++) dlq_add_url(s_pending_urls[i], NULL, batch);
    toast(sprites_download_idx, "Queued %d download(s)", s_pending_count);
}

static void confirm_urls_cb(int choice, void* u) {
    if (choice == 1) queue_pending(0);
}

static void confirm_urls(const char* text) {
    s_pending_count = split_urls(text, s_pending_urls, MAX_URLS);
    if (!s_pending_count) {
        dialog_message("No URLs found", "Enter one or more http:// or https:// links, separated by new lines or spaces.");
        return;
    }
    char msg[640];
    int len = snprintf(msg, sizeof(msg), "Download and install %d item(s)?\n", s_pending_count);
    for (int i = 0; i < s_pending_count && i < 5 && len < (int)sizeof(msg) - 1; i++)
        len += snprintf(msg + len, sizeof(msg) - len, "\n%s", s_pending_urls[i]);
    dialog_confirm("Install from URL", msg, "Install", false, confirm_urls_cb, NULL);
}

void urlinstall_prompt(void) {
    static char last[1024] = "https://";
    char buf[1024];
    if (!kbd_input("One or more URLs (CIA, ticket, 3DSX...)", last, buf, sizeof(buf), true)) return;
    str_copy(last, buf, sizeof(last));
    confirm_urls(buf);
}

// ---------------------------------------------------------------- QR scanner

#define CAM_W 400
#define CAM_H 240

typedef struct {
    Thread thread;
    volatile bool quit;
    volatile bool frame_ready;
    volatile Result error;
    LightLock lock;
    u16* tiled;           // 512x256 RGB565, tiled, written by the camera thread
    u16* gray_src;        // latest raw frame for decoding
    volatile bool decoding;
    char found[1024];
    volatile bool has_found;
    C3D_Tex tex;
    Tex3DS_SubTexture sub;
    C2D_Image img;
    bool tex_ok;
    struct quirc* q;
    float scan_t;
} Qr;

static void cam_thread(void* arg) {
    Qr* q = arg;
    u32 size = CAM_W * CAM_H * 2;
    u16* buf = linearAlloc(size);
    Handle recv = 0, err = 0;
    Result res = buf ? camInit() : R_SB_NO_MEMORY;
    if (R_SUCCEEDED(res)) {
        u32 unit = 0;
        if (R_SUCCEEDED(res = CAMU_SetSize(SELECT_OUT1, SIZE_CTR_TOP_LCD, CONTEXT_A)) &&
            R_SUCCEEDED(res = CAMU_SetOutputFormat(SELECT_OUT1, OUTPUT_RGB_565, CONTEXT_A)) &&
            R_SUCCEEDED(res = CAMU_SetFrameRate(SELECT_OUT1, FRAME_RATE_30)) && R_SUCCEEDED(res = CAMU_SetNoiseFilter(SELECT_OUT1, true)) &&
            R_SUCCEEDED(res = CAMU_SetAutoExposure(SELECT_OUT1, true)) && R_SUCCEEDED(res = CAMU_SetAutoWhiteBalance(SELECT_OUT1, true)) &&
            R_SUCCEEDED(res = CAMU_Activate(SELECT_OUT1)) && R_SUCCEEDED(res = CAMU_GetBufferErrorInterruptEvent(&err, PORT_CAM1)) &&
            R_SUCCEEDED(res = CAMU_SetTrimming(PORT_CAM1, false)) && R_SUCCEEDED(res = CAMU_GetMaxBytes(&unit, CAM_W, CAM_H)) &&
            R_SUCCEEDED(res = CAMU_SetTransferBytes(PORT_CAM1, unit, CAM_W, CAM_H)) && R_SUCCEEDED(res = CAMU_ClearBuffer(PORT_CAM1)) &&
            R_SUCCEEDED(res = CAMU_SetReceiving(&recv, buf, PORT_CAM1, size, (s16)unit)) && R_SUCCEEDED(res = CAMU_StartCapture(PORT_CAM1))) {
            while (!q->quit) {
                Handle evs[2] = {recv, err};
                s32 idx = -1;
                if (R_FAILED(svcWaitSynchronizationN(&idx, evs, 2, false, 100000000LL)) || idx < 0) continue;
                if (idx == 0) {
                    svcCloseHandle(recv);
                    recv = 0;
                    LightLock_Lock(&q->lock);
                    for (u32 y = 0; y < CAM_H; y++)
                        for (u32 x = 0; x < CAM_W; x++) q->tiled[tex_offset(x, y, 512)] = buf[y * CAM_W + x];
                    if (!q->decoding) memcpy(q->gray_src, buf, size);
                    q->frame_ready = true;
                    LightLock_Unlock(&q->lock);
                    CAMU_SetReceiving(&recv, buf, PORT_CAM1, size, (s16)unit);
                } else {
                    if (recv) svcCloseHandle(recv);
                    recv = 0;
                    CAMU_ClearBuffer(PORT_CAM1);
                    CAMU_SetReceiving(&recv, buf, PORT_CAM1, size, (s16)unit);
                    CAMU_StartCapture(PORT_CAM1);
                }
            }
            CAMU_StopCapture(PORT_CAM1);
            bool busy = false;
            while (R_SUCCEEDED(CAMU_IsBusy(&busy, PORT_CAM1)) && busy) svcSleepThread(1000000);
            CAMU_ClearBuffer(PORT_CAM1);
        }
        CAMU_Activate(SELECT_NONE);
        camExit();
    }
    if (recv) svcCloseHandle(recv);
    if (err) svcCloseHandle(err);
    if (buf) linearFree(buf);
    q->error = res;
}

typedef struct {
    Qr* q;
    u32 token_dummy;
} DecodeJob;

static void decode_work(void* arg) {
    Qr* q = arg;
    int w, h;
    u8* img = quirc_begin(q->q, &w, &h);
    LightLock_Lock(&q->lock);
    for (int i = 0; i < w * h; i++) {
        u16 px = q->gray_src[i];
        u32 r = (px >> 11) << 3, g = ((px >> 5) & 0x3F) << 2, b = (px & 0x1F) << 3;
        img[i] = (u8)((r * 77 + g * 150 + b * 29) >> 8);
    }
    LightLock_Unlock(&q->lock);
    quirc_end(q->q);
    int n = quirc_count(q->q);
    for (int i = 0; i < n && !q->has_found; i++) {
        struct quirc_code code;
        struct quirc_data data;
        quirc_extract(q->q, i, &code);
        if (quirc_decode(&code, &data) == QUIRC_SUCCESS) {
            str_copy(q->found, (const char*)data.payload, sizeof(q->found));
            q->has_found = true;
        }
    }
}

static void decode_done(void* arg) {
    Qr* q = arg;
    q->decoding = false;
}

static Qr* s_qr_alive;

static void qr_update(Screen* s) {
    Qr* q = s->data;
    s_qr_alive = q;
    if (q->frame_ready && q->tex_ok) {
        LightLock_Lock(&q->lock);
        memcpy(q->tex.data, q->tiled, 512 * 256 * 2);
        q->frame_ready = false;
        LightLock_Unlock(&q->lock);
        C3D_TexFlush(&q->tex);
    }
    q->scan_t += g_dt;
    if (!q->decoding && !q->has_found && q->scan_t > 0.25f && q->q) {
        q->scan_t = 0;
        q->decoding = true;
        jobs_submit(decode_work, decode_done, q);
    }
    if (q->has_found && !dialog_active()) {
        audio_play(SFX_CHIME);
        confirm_urls(q->found);
        q->has_found = false;
        q->found[0] = 0;
        q->scan_t = -2.0f;  // pause scanning briefly
    }
    if (tap_inside(40, SCR_H - 62, BOT_W - 80, 36) || (g_in.down & KEY_A)) {
        audio_play(SFX_SELECT);
        urlinstall_prompt();
    }
}

static void qr_draw_top(Screen* s) {
    Qr* q = s->data;
    draw_rect(0, 0, TOP_W, SCR_H, C2D_Color32(20, 20, 24, 255));
    if (q->tex_ok && R_SUCCEEDED(q->error)) draw_image(&q->img, 0, 0, CAM_W, CAM_H, 1.0f);
    if (R_FAILED(q->error)) {
        char msg[200];
        result_format(msg, sizeof(msg), q->error);
        draw_text("Camera unavailable", TOP_W / 2, 90, 0.6f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
        draw_text_wrap(msg, 40, 120, 0.42f, C2D_Color32(220, 220, 220, 255), TOP_W - 80, 4);
        return;
    }
    // target overlay with animated corners
    float pulse = 1.0f + 0.04f * sinf(g_time * 4);
    float sz = 150 * pulse, cx = TOP_W / 2, cy = SCR_H / 2;
    float x0 = cx - sz / 2, y0 = cy - sz / 2, len = 30, t = 5;
    u32 c = g_theme.accent;
    float d = 3.0f;
    draw_rect(0, 0, TOP_W, y0, C2D_Color32(0, 0, 0, 90));
    draw_rect(0, y0 + sz, TOP_W, SCR_H - y0 - sz, C2D_Color32(0, 0, 0, 90));
    draw_rect(0, y0, x0, sz, C2D_Color32(0, 0, 0, 90));
    draw_rect(x0 + sz, y0, TOP_W - x0 - sz, sz, C2D_Color32(0, 0, 0, 90));
    float xs[4] = {x0, x0 + sz - len, x0, x0 + sz - len};
    float ys[4] = {y0, y0, y0 + sz - t, y0 + sz - t};
    for (int i = 0; i < 4; i++) draw_rrect(xs[i] + stereo(d), ys[i], len, t, 2, c);
    float vx[4] = {x0, x0 + sz - t, x0, x0 + sz - t};
    float vy[4] = {y0, y0, y0 + sz - len, y0 + sz - len};
    for (int i = 0; i < 4; i++) draw_rrect(vx[i] + stereo(d), vy[i], t, len, 2, c);
    float scan = y0 + fmodf(g_time * 90, sz);
    draw_rect(x0 + 8 + stereo(d), scan, sz - 16, 2, color_alpha(c, 0.8f));
    draw_rrect(TOP_W / 2 - 110 + stereo(2), 12, 220, 22, 11, C2D_Color32(0, 0, 0, 140));
    draw_text("Point the camera at a QR code", TOP_W / 2 + stereo(2), 15, 0.45f, C2D_Color32(255, 255, 255, 255), ALIGN_CENTER);
}

static void qr_draw_bottom(Screen* s) {
    bg_bottom_draw();
    draw_rrect(16, HEADER_H + 14, BOT_W - 32, 110, 16, g_theme.card);
    draw_sprite_c(sprites_qr_idx, 52, HEADER_H + 52, 40, g_theme.accent);
    draw_text("Scan to install", 86, HEADER_H + 30, 0.56f, g_theme.text, ALIGN_LEFT);
    draw_text_wrap("QR codes can hold one or more download links (one per line). Each link is downloaded and installed through the queue.",
                   86, HEADER_H + 54, 0.4f, g_theme.text_dim, BOT_W - 112, 4);
    button(40, SCR_H - 62, BOT_W - 80, 36, "Type URLs instead", sprites_url_idx, g_theme.accent, C2D_Color32(255, 255, 255, 255));
    header_bar("Scan QR code", true);
}

static void qr_destroy(Screen* s) {
    Qr* q = s->data;
    q->quit = true;
    if (q->thread) {
        threadJoin(q->thread, U64_MAX);
        threadFree(q->thread);
    }
    while (q->decoding) {
        jobs_poll();
        svcSleepThread(5000000);
    }
    if (q->q) quirc_destroy(q->q);
    if (q->tex_ok) C3D_TexDelete(&q->tex);
    free(q->tiled);
    free(q->gray_src);
    if (s_qr_alive == q) s_qr_alive = NULL;
}

Screen* qr_screen_new(void) {
    Screen* s = screen_new("Scan QR", sizeof(Qr));
    if (!s) return NULL;
    Qr* q = s->data;
    LightLock_Init(&q->lock);
    q->tiled = calloc(512 * 256, 2);
    q->gray_src = calloc(CAM_W * CAM_H, 2);
    q->q = quirc_new();
    if (q->q && quirc_resize(q->q, CAM_W, CAM_H) < 0) {
        quirc_destroy(q->q);
        q->q = NULL;
    }
    q->tex_ok = q->tiled && C3D_TexInit(&q->tex, 512, 256, GPU_RGB565);
    if (q->tex_ok) {
        memset(q->tex.data, 0, q->tex.size);
        C3D_TexSetFilter(&q->tex, GPU_LINEAR, GPU_LINEAR);
        q->sub = (Tex3DS_SubTexture){CAM_W, CAM_H, 0.0f, 1.0f, CAM_W / 512.0f, 1.0f - CAM_H / 256.0f};
        q->img.tex = &q->tex;
        q->img.subtex = &q->sub;
    }
    if (q->tiled && q->gray_src) q->thread = thread_spawn(cam_thread, q, 0x10000, 0x1A, true);
    else q->error = R_SB_NO_MEMORY;
    s->update = qr_update;
    s->draw_top = qr_draw_top;
    s->draw_bottom = qr_draw_bottom;
    s->destroy = qr_destroy;
    return s;
}

// ---------------------------------------------------------------- network receive (FBI protocol)
// Client connects to port 5000, sends a big-endian u32 length followed by newline-separated URLs.
// We reply with a single byte once every item from that request has finished, exactly like FBI,
// so servefiles.py / sendurls.py keep serving until the installs complete.

#define NET_PORT 5000

typedef struct {
    Thread thread;
    volatile bool quit;
    LightLock lock;
    char status[160];
    char ip[32];
    int received_total;
    int listen_fd;
    volatile int request;      // 0 idle, 1 awaiting user confirmation
    volatile int answer;       // -1 pending, 0 no, 1 yes
    char urls[MAX_URLS][512];
    int url_count;
} Net;

static void net_status(Net* n, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    LightLock_Lock(&n->lock);
    vsnprintf(n->status, sizeof(n->status), fmt, ap);
    LightLock_Unlock(&n->lock);
    va_end(ap);
}

static int recv_all(Net* n, int fd, void* buf, size_t len) {
    size_t got = 0;
    u64 start = osGetTime();
    while (got < len && !n->quit) {
        int r = recv(fd, (u8*)buf + got, len - got, 0);
        if (r > 0) {
            got += r;
            start = osGetTime();
        } else if (r == 0) {
            return -1;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (osGetTime() - start > 10000) return -1;
            svcSleepThread(10000000);
        } else {
            return -1;
        }
    }
    return got == len ? 0 : -1;
}

static void send_ack(int fd) {
    u8 ack = 0;
    for (int i = 0; i < 100; i++) {
        int r = send(fd, &ack, 1, 0);
        if (r == 1 || (r < 0 && errno != EAGAIN)) break;
        svcSleepThread(10000000);
    }
}

static void net_thread(void* arg) {
    Net* n = arg;
    while (!n->quit) {
        struct sockaddr_in client;
        socklen_t cl = sizeof(client);
        int fd = accept(n->listen_fd, (struct sockaddr*)&client, &cl);
        if (fd < 0) {
            svcSleepThread(50000000);
            continue;
        }
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        net_status(n, "Connected to %s", inet_ntoa(client.sin_addr));
        u32 size = 0;
        if (recv_all(n, fd, &size, 4) != 0) {
            close(fd);
            net_status(n, "Connection dropped before sending data");
            continue;
        }
        size = ntohl(size);
        if (size == 0 || size > MAX_URLS * 512) {
            close(fd);
            net_status(n, "Payload too large (%lu bytes)", (unsigned long)size);
            continue;
        }
        char* payload = calloc(1, size + 1);
        if (!payload || recv_all(n, fd, payload, size) != 0) {
            free(payload);
            close(fd);
            net_status(n, "Failed to read the URL list");
            continue;
        }
        n->url_count = split_urls(payload, n->urls, MAX_URLS);
        free(payload);
        if (!n->url_count) {
            send_ack(fd);
            close(fd);
            net_status(n, "Received no valid URLs");
            continue;
        }
        n->answer = -1;
        n->request = 1;
        while (n->answer < 0 && !n->quit) svcSleepThread(50000000);
        n->request = 0;
        if (n->answer == 1) {
            u32 batch = dlq_new_batch();
            for (int i = 0; i < n->url_count; i++) dlq_add_url(n->urls[i], NULL, batch);
            n->received_total += n->url_count;
            net_status(n, "Installing %d item(s)...", n->url_count);
            while (!n->quit && !dlq_batch_finished(batch)) svcSleepThread(200000000);
            net_status(n, "Finished. Waiting for the next request.");
        } else {
            net_status(n, "Request declined");
        }
        send_ack(fd);
        close(fd);
    }
}

static Net* s_net_ctx;

static void net_answer_cb(int choice, void* u) {
    Net* n = u;
    if (s_net_ctx == n) n->answer = choice == 1 ? 1 : 0;
}

static void net_update(Screen* s) {
    Net* n = s->data;
    s_net_ctx = n;
    if (n->request == 1 && n->answer < 0 && !dialog_active()) {
        char msg[640];
        int len = snprintf(msg, sizeof(msg), "Install %d item(s) sent from your computer?\n", n->url_count);
        for (int i = 0; i < n->url_count && i < 5 && len < (int)sizeof(msg) - 1; i++) len += snprintf(msg + len, sizeof(msg) - len, "\n%s", n->urls[i]);
        n->answer = -2;  // dialog open
        dialog_confirm("Receive URLs", msg, "Install", false, net_answer_cb, n);
    }
}

static void net_draw_top(Screen* s) {
    Net* n = s->data;
    char sub[200];
    snprintf(sub, sizeof(sub), "On your PC run:\npython servefiles.py %s <files>\npython sendurls.py %s <urls>", n->ip, n->ip);
    tool_top("Receive over network", sub, sprites_network_idx);
    float d = 2;
    draw_rrect(60 + stereo(d), 192, TOP_W - 120, 36, 18, g_theme.card);
    char addr[64];
    snprintf(addr, sizeof(addr), "%s : %d", n->ip, NET_PORT);
    draw_text(addr, TOP_W / 2 + stereo(d + 1), 199, 0.62f, g_theme.accent_dark, ALIGN_CENTER);
}

static void net_draw_bottom(Screen* s) {
    Net* n = s->data;
    bg_bottom_draw();
    float cy = 110;
    for (int i = 3; i >= 1; i--) {
        float r = 20 + i * 18 + fmodf(g_time * 30, 18);
        draw_circle(BOT_W / 2, cy, r, color_alpha(g_theme.accent, 0.05f * (4 - i)));
    }
    draw_circle(BOT_W / 2, cy, 30, g_theme.accent);
    draw_sprite_c(sprites_network_idx, BOT_W / 2, cy, 32, C2D_Color32(255, 255, 255, 255));
    char st[160];
    LightLock_Lock(&n->lock);
    str_copy(st, n->status, sizeof(st));
    LightLock_Unlock(&n->lock);
    draw_text_clip(st, BOT_W / 2, 160, 0.48f, g_theme.text, BOT_W - 20, ALIGN_CENTER);
    char tot[64];
    snprintf(tot, sizeof(tot), "%d URL(s) received this session", n->received_total);
    draw_text(tot, BOT_W / 2, 182, 0.4f, g_theme.text_dim, ALIGN_CENTER);
    draw_text("Compatible with FBI's servefiles.py and sendurls.py", BOT_W / 2, 210, 0.38f, g_theme.text_dim, ALIGN_CENTER);
    header_bar("Network install", true);
}

static void net_destroy(Screen* s) {
    Net* n = s->data;
    n->quit = true;
    n->answer = 0;
    if (n->thread) {
        threadJoin(n->thread, U64_MAX);
        threadFree(n->thread);
    }
    if (n->listen_fd >= 0) close(n->listen_fd);
    if (s_net_ctx == n) s_net_ctx = NULL;
}

Screen* netrecv_screen_new(void) {
    Screen* s = screen_new("Network", sizeof(Net));
    if (!s) return NULL;
    Net* n = s->data;
    LightLock_Init(&n->lock);
    n->listen_fd = -1;
    struct in_addr addr = {(in_addr_t)gethostid()};
    str_copy(n->ip, inet_ntoa(addr), sizeof(n->ip));
    s->update = net_update;
    s->draw_top = net_draw_top;
    s->draw_bottom = net_draw_bottom;
    s->destroy = net_destroy;
    if (!http_online() || addr.s_addr == 0) {
        net_status(n, "Not connected to Wi-Fi");
        return s;
    }
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    struct sockaddr_in server = {0};
    server.sin_family = AF_INET;
    server.sin_port = htons(NET_PORT);
    server.sin_addr.s_addr = addr.s_addr;
    if (fd < 0 || bind(fd, (struct sockaddr*)&server, sizeof(server)) < 0 || listen(fd, 5) < 0) {
        if (fd >= 0) close(fd);
        net_status(n, "Couldn't open port %d (errno %d)", NET_PORT, errno);
        return s;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    n->listen_fd = fd;
    net_status(n, "Waiting for a connection...");
    n->thread = thread_spawn(net_thread, n, 0x8000, 0x30, true);
    return s;
}
