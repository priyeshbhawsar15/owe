/* Span groups in the renderer: two outputs in one group show one picture,
 * each its own part of it. Real EGL, libmpv, image decode and the Wayland
 * draw loop; only the compositor's frame callbacks come from the test. */
#include <stdbool.h>
#include <epoxy/gl.h>
#include <EGL/egl.h>

#include "../src/render/egl.c"
#include "../src/render/wayland.c"
#include "../src/render/mpv.c"
#include "render_ipc.h"
#include "common_ipc.h"
#include "owe_spawn.h"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static owe_app_t app;
static struct owe_wayland wl;
static owe_output_t outputs[2];
static int peer;
static int client;
static int failures;
static char root[] = "/tmp/owe-span-render-XXXXXX";

owe_app_t *owe_app_get(void) { return &app; }
void owe_app_request_render(void) { owe_wayland_request_render(&wl); }
void owe_app_on_outputs_changed(void) {}

static int init_display(void) {
    EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, NULL, NULL)) return 77;
    CHECK(eglBindAPI(EGL_OPENGL_API));
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
                     EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint count;
    CHECK(eglChooseConfig(display, attrs, &config, 1, &count) && count == 1);
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, NULL);
    CHECK(context != EGL_NO_CONTEXT);
    app.egl = calloc(1, sizeof(*app.egl));
    CHECK(app.egl);
    *app.egl = (struct owe_egl){.display = display, .context = context, .config = config};
    wl.egl = app.egl;
    wl.outputs = outputs;
    wl.output_count = 2;
    app.wl = &wl;
    for (int i = 0; i < 2; i++) {
        owe_output_t *out = &outputs[i];
        /* Two portrait screens side by side: together exactly 128x72. */
        out->width = 64;
        out->height = 72;
        out->buffer_w = out->width;
        out->buffer_h = out->height;
        out->scale = 1;
        out->configured = out->frame_ready = out->frame_pending = 1;
        out->owner = &wl;
        out->span_group = -1;
        snprintf(out->name, sizeof(out->name), "OWE-TEST-%d", i);
        EGLint size[] = {EGL_WIDTH, out->width, EGL_HEIGHT, out->height, EGL_NONE};
        out->egl_surface = eglCreatePbufferSurface(display, config, size);
        CHECK(out->egl_surface != EGL_NO_SURFACE);
        CHECK(owe_egl_prepare_output(app.egl, out) == 0);
    }
    outputs[0].next = &outputs[1];
    app.mpv = owe_mpv_new(&wl);
    CHECK(app.mpv);
    int sockets[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    peer = sockets[1];
    wl.display = wl_display_connect_to_fd(sockets[0]);
    CHECK(wl.display);
    for (int i = 0; i < 2; i++) {
        outputs[i].surface = (struct wl_surface *)wl_proxy_create((struct wl_proxy *)wl.display, &wl_surface_interface);
        CHECK(outputs[i].surface);
    }
    app.still = owe_still_new(&wl, app.egl);
    app.transition = owe_still_new(&wl, app.egl);
    CHECK(app.still && app.transition);
    char socket_path[256];
    snprintf(socket_path, sizeof(socket_path), "%s/render.sock", root);
    app.ipc = owe_render_ipc_new(socket_path);
    CHECK(app.ipc);
    client = owe_ipc_connect(socket_path);
    CHECK(client >= 0);
    owe_render_ipc_accept(app.ipc);
    return 0;
}

static void tick(void) {
    owe_render_ipc_poll_clients(app.ipc);
    owe_render_ipc_poll_still(app.ipc);
    if (owe_still_busy(app.transition)) {
        owe_still_poll(app.transition);
        owe_app_request_render();
    }
    if (owe_mpv_process_updates(app.mpv)) owe_app_request_render();
    for (int i = 0; i < 2; i++) {
        if (outputs[i].frame_callback) frame_done(&outputs[i], outputs[i].frame_callback, 0);
    }
    owe_wayland_render_pending(&wl);
    usleep(16000);
}

static void run_ms(int ms) {
    int64_t end = now_ms() + ms;
    do { tick(); } while (now_ms() < end);
}

static void command(const char *line) {
    CHECK(owe_ipc_send_line(client, line) == 0);
    struct pollfd pfd = {.fd = client, .events = POLLIN};
    int64_t deadline = now_ms() + 5000;
    while (poll(&pfd, 1, 0) == 0 && now_ms() < deadline) tick();
    char reply[8192];
    CHECK(owe_ipc_recv_line(client, reply, sizeof(reply)) == 0);
    if (!strstr(reply, "\"status\":\"ok\"")) fprintf(stderr, "command %s: %s\n", line, reply);
    CHECK(strstr(reply, "\"status\":\"ok\""));
}

/* Read one pixel of an output, with y counted from the top of the screen. */
static void pixel(int i, int x, int y, unsigned char rgba[4]) {
    CHECK(owe_egl_prepare_output(app.egl, &outputs[i]) == 0);
    glReadPixels(x, outputs[i].height - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    CHECK(glGetError() == GL_NO_ERROR);
}

enum colour { RED, BLUE, GREEN, WHITE, OTHER };

static enum colour colour_at(int i, int x, int y) {
    unsigned char p[4];
    pixel(i, x, y, p);
    if (p[0] > 200 && p[1] > 200 && p[2] > 200) return WHITE;
    if (p[0] > 200 && p[1] < 60 && p[2] < 60) return RED;
    if (p[0] < 60 && p[1] < 60 && p[2] > 200) return BLUE;
    if (p[0] < 60 && p[1] > 90 && p[2] < 60) return GREEN;
    return OTHER;
}

/* The left screen shows the picture's left half, the right screen its right
 * half, both the right way up. */
static bool shows_halves(void) {
    return colour_at(0, 32, 18) == RED && colour_at(0, 32, 54) == GREEN &&
           colour_at(1, 32, 18) == BLUE && colour_at(1, 32, 54) == WHITE;
}

static void verify(bool condition, const char *description) {
    printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    fflush(stdout);
    if (!condition) failures++;
}

static const char *QUADS =
    "color=red:s=64x36:r=30:d=4[a];color=blue:s=64x36:r=30:d=4[b];"
    "color=green:s=64x36:r=30:d=4[c];color=white:s=64x36:r=30:d=4[d];"
    "[a][b]hstack[t];[c][d]hstack[u];[t][u]vstack[out0]";

static void make_media(void) {
    char path[256], log[2048];
    snprintf(path, sizeof(path), "%s/quads.png", root);
    char *png[] = {"ffmpeg", "-v", "error", "-f", "lavfi", "-i", (char *)QUADS,
                   "-frames:v", "1", "-threads", "1", path, NULL};
    CHECK(owe_spawn_capture("ffmpeg", png, log, sizeof(log), 10000) == 0);
    snprintf(path, sizeof(path), "%s/quads.mp4", root);
    char *mp4[] = {"ffmpeg", "-v", "error", "-f", "lavfi", "-i", (char *)QUADS,
                   "-c:v", "libx264", "-threads", "1", "-pix_fmt", "yuv420p", path, NULL};
    CHECK(owe_spawn_capture("ffmpeg", mp4, log, sizeof(log), 10000) == 0);
}

static const char *SPAN =
    "{\"cmd\":\"span\",\"outputs\":["
    "{\"name\":\"OWE-TEST-0\",\"group\":0,\"x\":0,\"y\":0,\"w\":0.5,\"h\":1},"
    "{\"name\":\"OWE-TEST-1\",\"group\":0,\"x\":0.5,\"y\":0,\"w\":0.5,\"h\":1}]}";

static void load(const char *file, const char *kind) {
    char line[1024];
    snprintf(line, sizeof(line), "{\"cmd\":\"load\",\"path\":\"%s/%s\",\"kind\":\"%s\"}", root, file, kind);
    command(line);
}

int main(void) {
    CHECK(mkdtemp(root));
    make_media();
    int rc = init_display();
    if (rc) return rc;
    command("{\"cmd\":\"fade\",\"ms\":0}");

    /* no_span_unchanged: without a span each screen crops the picture on
     * its own, so both show its middle: red|blue on top. */
    load("quads.mp4", "video");
    run_ms(500);
    verify(colour_at(0, 8, 18) == RED && colour_at(0, 56, 18) == BLUE &&
           colour_at(1, 8, 18) == RED && colour_at(1, 56, 18) == BLUE,
           "no_span_unchanged: each screen crops the video to its own middle");

    /* span_video_halves */
    command(SPAN);
    run_ms(300);
    verify(shows_halves(), "span_video_halves: two screens show one video between them");

    /* Clearing the span returns each screen to its own crop. */
    command("{\"cmd\":\"span\",\"outputs\":[]}");
    run_ms(300);
    verify(colour_at(0, 8, 18) == RED && colour_at(0, 56, 18) == BLUE &&
           colour_at(1, 8, 18) == RED && colour_at(1, 56, 18) == BLUE,
           "an empty span list restores each screen's own crop");

    /* span_still_halves */
    command(SPAN);
    load("quads.png", "still");
    {
        int64_t deadline = now_ms() + 5000;
        while (!owe_still_has_image(app.still) && now_ms() < deadline) tick();
    }
    run_ms(300);
    verify(shows_halves(), "span_still_halves: two screens show one still between them");

    /* A slice for a screen the renderer does not have is ignored. */
    command("{\"cmd\":\"span\",\"outputs\":["
            "{\"name\":\"OWE-TEST-0\",\"group\":0,\"x\":0,\"y\":0,\"w\":0.5,\"h\":1},"
            "{\"name\":\"OWE-TEST-1\",\"group\":0,\"x\":0.5,\"y\":0,\"w\":0.5,\"h\":1},"
            "{\"name\":\"NOT-HERE\",\"group\":1,\"x\":0,\"y\":0,\"w\":1,\"h\":1}]}");
    run_ms(200);
    verify(shows_halves(), "a slice for a missing screen is ignored");

    /* span_canvas_size_mixed_density: the canvas has the group's shape at
     * the density of its sharpest screen. */
    {
        int w = 0, h = 0, mw = 0, mh = 0;
        outputs[1].scale = 2;
        outputs[1].buffer_w = 128;
        outputs[1].buffer_h = 144;
        owe_wayland_span_canvas_size(&wl, 0, &w, &h);
        owe_wayland_outputs_max_size(&wl, &mw, &mh);
        verify(w == 256 && h == 144 && mw >= 256 && mh >= 144,
               "span_canvas_size_mixed_density: canvas 256x144, counted in the max size");
        outputs[1].scale = 1;
        outputs[1].buffer_w = 64;
        outputs[1].buffer_h = 72;
    }

    close(client);
    owe_render_ipc_free(app.ipc);
    owe_still_free(app.transition);
    owe_still_free(app.still);
    owe_mpv_free(app.mpv);
    for (int i = 0; i < 2; i++) {
        if (outputs[i].frame_callback) wl_callback_destroy(outputs[i].frame_callback);
        wl_proxy_destroy((struct wl_proxy *)outputs[i].surface);
        owe_egl_destroy_output(app.egl, &outputs[i]);
    }
    owe_egl_free(app.egl);
    wl_display_disconnect(wl.display);
    close(peer);
    char log[1024];
    char *remove[] = {"rm", "-rf", "--", root, NULL};
    CHECK(owe_spawn_capture("rm", remove, log, sizeof(log), 5000) == 0);
    return failures ? 1 : 0;
}
