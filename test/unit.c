#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "span.h"
#include "yyjson.h"
#include "shell.h"
#include "strutil.h"
#include "xdg.h"

static int failures = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);                                    \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static void test_kind(void) {
    CHECK(owe_kind_from_path("a.mp4") == OWE_KIND_VIDEO, "mp4 is video");
    CHECK(owe_kind_from_path("A.MP4") == OWE_KIND_VIDEO, "MP4 is video");
    CHECK(owe_kind_from_path("a.webm") == OWE_KIND_VIDEO, "webm is video");
    CHECK(owe_kind_from_path("a.mkv") == OWE_KIND_VIDEO, "mkv is video");
    CHECK(owe_kind_from_path("a.mov") == OWE_KIND_VIDEO, "mov is video");
    CHECK(owe_kind_from_path("a.avi") == OWE_KIND_VIDEO, "avi is video");
    CHECK(owe_kind_from_path("a.m4v") == OWE_KIND_VIDEO, "m4v is video");
    CHECK(owe_kind_from_path("a.mpeg") == OWE_KIND_VIDEO, "mpeg is video");
    CHECK(owe_kind_from_path("a.mpg") == OWE_KIND_VIDEO, "mpg is video");
    CHECK(owe_kind_from_path("a.ts") == OWE_KIND_VIDEO, "ts is video");
    CHECK(owe_kind_from_path("a.m2ts") == OWE_KIND_VIDEO, "m2ts is video");
    CHECK(owe_kind_from_path("a.mts") == OWE_KIND_VIDEO, "mts is video");
    CHECK(owe_kind_from_path("a.wmv") == OWE_KIND_VIDEO, "wmv is video");
    CHECK(owe_kind_from_path("a.asf") == OWE_KIND_VIDEO, "asf is video");
    CHECK(owe_kind_from_path("a.flv") == OWE_KIND_VIDEO, "flv is video");
    CHECK(owe_kind_from_path("a.f4v") == OWE_KIND_VIDEO, "f4v is video");
    CHECK(owe_kind_from_path("a.ogv") == OWE_KIND_VIDEO, "ogv is video");
    CHECK(owe_kind_from_path("a.3gp") == OWE_KIND_VIDEO, "3gp is video");
    CHECK(owe_kind_from_path("a.3g2") == OWE_KIND_VIDEO, "3g2 is video");
    CHECK(owe_kind_from_path("a.apng") == OWE_KIND_VIDEO, "apng is video");
    CHECK(owe_kind_from_path("a.TS") == OWE_KIND_VIDEO, "TS is video");
    CHECK(owe_kind_from_path("a.gif") == OWE_KIND_GIF, "gif is gif");
    CHECK(owe_kind_from_path("a.GIF") == OWE_KIND_GIF, "GIF is gif");
    CHECK(owe_kind_from_path("a.png") == OWE_KIND_STILL, "png is still");
    CHECK(owe_kind_from_path("a.jpg") == OWE_KIND_STILL, "jpg is still");
    CHECK(owe_kind_from_path("a.webp") == OWE_KIND_STILL, "webp is still");
    CHECK(owe_kind_from_path("a.avif") == OWE_KIND_STILL, "avif is still");
    CHECK(owe_kind_from_path("a.txt") == OWE_KIND_UNKNOWN, "txt is unknown");
    CHECK(owe_kind_from_path("") == OWE_KIND_UNKNOWN, "empty is unknown");
    CHECK(owe_kind_from_path(NULL) == OWE_KIND_UNKNOWN, "null is unknown");
    CHECK(strcmp(owe_kind_to_string(OWE_KIND_VIDEO), "video") == 0, "kind video string");
    CHECK(strcmp(owe_kind_to_string(OWE_KIND_GIF), "gif") == 0, "kind gif string");
    CHECK(strcmp(owe_kind_to_string(OWE_KIND_STILL), "still") == 0, "kind still string");
}

static void test_trim(void) {
    char a[] = "  hello  ";
    char b[] = "x";
    char c[] = "   ";
    owe_trim(a);
    owe_trim(b);
    owe_trim(c);
    CHECK(strcmp(a, "hello") == 0, "trim spaces");
    CHECK(strcmp(b, "x") == 0, "trim single");
    CHECK(strcmp(c, "") == 0, "trim all");
}

static void test_config_defaults(void) {
    owe_config_t cfg;
    owe_config_defaults(&cfg);
    CHECK(cfg.pause_fullscreen, "default pause fullscreen");
    CHECK(!cfg.pause_occupied_workspace, "default do not pause occupied");
    CHECK(!cfg.battery_poster, "default no battery poster");
    CHECK(strcmp(cfg.battery_mode, "play") == 0, "default battery mode");
    CHECK(cfg.gif_fps == 20, "default gif fps");
    CHECK(cfg.gif_crf == 20, "default gif crf");
    CHECK(cfg.cache_max_mb == 512, "default cache budget");
    CHECK(cfg.fade_ms == 250, "default fade");
    CHECK(cfg.render_audio, "default audio on");
}

static bool load_audio_config(owe_config_t *cfg, const char *text) {
    char path[] = "/tmp/owe-config-audio-XXXXXX";
    int fd = mkstemp(path);
    FILE *f;
    bool ok;
    CHECK(fd >= 0, "mkstemp");
    f = fdopen(fd, "w");
    fputs(text, f);
    fclose(f);
    owe_config_defaults(cfg);
    ok = owe_config_load(cfg, path) == 0;
    unlink(path);
    return ok;
}

static void test_config_audio(void) {
    owe_config_t cfg;
    CHECK(load_audio_config(&cfg, "[render]\naudio = false\n") && !cfg.render_audio, "audio = false");
    CHECK(load_audio_config(&cfg, "[render]\naudio = true\n") && cfg.render_audio, "audio = true");
    CHECK(!load_audio_config(&cfg, "[render]\naudio = maybe\n"), "audio = maybe is invalid");
}

static void test_config_multiline(void) {
    char path[] = "/tmp/owe-config-multiline-XXXXXX";
    int fd = mkstemp(path);
    owe_config_t cfg;
    FILE *f;
    CHECK(fd >= 0, "mkstemp");
    f = fdopen(fd, "w");
    fprintf(f, "[pause]\nblocklist = [\n  \"obs\",\n  'steam',\n]\n"
               "[transcode]\ncache_max_mb = 128\n"
               "[unknown]\nkey = 1\n");
    fclose(f);
    owe_config_defaults(&cfg);
    CHECK(owe_config_load(&cfg, path) == 0, "multiline config loads");
    CHECK(cfg.blocklist_count == 2, "multiline blocklist count");
    CHECK(strcmp(cfg.blocklist[0], "obs") == 0, "multiline blocklist 0");
    CHECK(strcmp(cfg.blocklist[1], "steam") == 0, "multiline blocklist 1");
    CHECK(cfg.cache_max_mb == 128, "cache budget parsed");
    unlink(path);
}

static void test_config_load(void) {
    char path[] = "/tmp/owe-config-test-XXXXXX";
    int fd = mkstemp(path);
    owe_config_t cfg;
    FILE *f;
    CHECK(fd >= 0, "mkstemp");
    f = fdopen(fd, "w");
    fprintf(f, "# comment\n[pause]\nfullscreen = false\noccupied_workspace = no\n"
               "battery_poster = false\nbattery_mode = \"pause\"\n"
               "blocklist = [obs, steam]\n[transcode]\ngif_fps = 15\ngif_crf = 23\n"
               "[render]\nfade_ms = 100\n");
    fclose(f);
    owe_config_defaults(&cfg);
    CHECK(owe_config_load(&cfg, path) == 0, "config load");
    CHECK(!cfg.pause_fullscreen, "parse fullscreen false");
    CHECK(!cfg.pause_occupied_workspace, "parse occupied false");
    CHECK(!cfg.battery_poster, "parse battery poster false");
    CHECK(strcmp(cfg.battery_mode, "pause") == 0, "parse battery mode");
    CHECK(cfg.gif_fps == 15, "parse gif fps");
    CHECK(cfg.gif_crf == 23, "parse gif crf");
    CHECK(cfg.fade_ms == 100, "parse fade");
    CHECK(cfg.blocklist_count == 2, "parse blocklist count");
    CHECK(strcmp(cfg.blocklist[0], "obs") == 0, "parse blocklist 0");
    CHECK(strcmp(cfg.blocklist[1], "steam") == 0, "parse blocklist 1");
    unlink(path);
}


static int load_text(owe_config_t *cfg, const char *text) {
    char path[] = "/tmp/owe-config-span-XXXXXX";
    int fd = mkstemp(path);
    FILE *f;
    int rc;
    if (fd < 0) return -2;
    f = fdopen(fd, "w");
    fputs(text, f);
    fclose(f);
    rc = owe_config_load(cfg, path);
    unlink(path);
    return rc;
}

static void test_config_span_default(void) {
    owe_config_t cfg;
    owe_config_defaults(&cfg);
    CHECK(cfg.span_group_count == 0, "no span groups by default");
}

static void test_config_span_single_line(void) {
    owe_config_t cfg;
    owe_config_defaults(&cfg);
    CHECK(load_text(&cfg, "[span]\ngroups = [[\"DP-2\", \"DP-3\"]]\n") == 0, "span loads");
    CHECK(cfg.span_group_count == 1, "one span group");
    CHECK(cfg.span_group_size[0] == 2, "two members");
    CHECK(strcmp(cfg.span_groups[0][0], "DP-2") == 0, "first member");
    CHECK(strcmp(cfg.span_groups[0][1], "DP-3") == 0, "second member");
}

static void test_config_span_multiline(void) {
    owe_config_t cfg;
    owe_config_defaults(&cfg);
    CHECK(load_text(&cfg, "[span]\ngroups = [\n  [\"DP-2\", \"DP-3\"],\n"
                          "  [\"Some Desc 0x1\", 'HDMI-A-1'],\n]\n"
                          "[render]\nfade_ms = 120\n") == 0,
          "multiline span loads");
    CHECK(cfg.span_group_count == 2, "two span groups");
    CHECK(strcmp(cfg.span_groups[1][0], "Some Desc 0x1") == 0, "description member");
    CHECK(strcmp(cfg.span_groups[1][1], "HDMI-A-1") == 0, "single-quoted member");
    CHECK(cfg.fade_ms == 120, "keys after a multiline span still load");
}

static void test_config_span_json(void) {
    owe_config_t cfg;
    char json[512];
    owe_config_defaults(&cfg);
    CHECK(owe_config_span_json(&cfg, json, sizeof(json)) == 0 && strcmp(json, "[]") == 0,
          "no groups is an empty array");
    CHECK(load_text(&cfg, "[span]\ngroups = [[\"DP-2\", \"Desk \\\"A\\\"\"]]\n") == 0, "span loads");
    CHECK(owe_config_span_json(&cfg, json, sizeof(json)) == 0 &&
              strcmp(json, "[[\"DP-2\",\"Desk \\\"A\\\"\"]]") == 0,
          "groups are reported as quoted JSON");
    CHECK(owe_config_span_json(&cfg, json, 8) != 0, "a short buffer fails");
}

static void test_config_span_invalid(void) {
    owe_config_t cfg;
    owe_config_defaults(&cfg);
    CHECK(load_text(&cfg, "[span]\ngroups = [[\"DP-2\"\n") != 0, "unterminated span fails");
    CHECK(cfg.span_group_count == 0, "failed load leaves span unchanged");
    CHECK(load_text(&cfg, "[span]\ngroups = [[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\"]]\n") != 0,
          "nine members fail");
    CHECK(load_text(&cfg, "[span]\ngroups = [\"DP-2\", \"DP-3\"]\n") != 0, "flat list fails");
    CHECK(cfg.span_group_count == 0, "span still unchanged");
}


static const char *DESK_MONITORS =
    "[{\"name\":\"DP-6\",\"description\":\"Wide Main\",\"x\":0,\"y\":0,\"width\":3840,"
    "\"height\":2160,\"scale\":1.5,\"transform\":0,\"disabled\":false},"
    "{\"name\":\"DP-5\",\"description\":\"Lenovo A\",\"x\":2560,\"y\":0,\"width\":1920,"
    "\"height\":1080,\"scale\":1,\"transform\":1,\"disabled\":false},"
    "{\"name\":\"DP-4\",\"description\":\"Lenovo B\",\"x\":3640,\"y\":0,\"width\":1920,"
    "\"height\":1080,\"scale\":1,\"transform\":3,\"disabled\":%s}]";

static size_t layout(const char *monitors_json, const char *config, owe_span_slice_t *out) {
    owe_config_t cfg;
    yyjson_doc *doc = yyjson_read(monitors_json, strlen(monitors_json), 0);
    size_t n;
    owe_config_defaults(&cfg);
    if (load_text(&cfg, config) != 0) return 99;
    n = owe_span_layout(yyjson_doc_get_root(doc), &cfg, out, 8);
    yyjson_doc_free(doc);
    return n;
}

static bool near(double a, double b) { return a - b < 1e-4 && b - a < 1e-4; }

static bool slice_is(const owe_span_slice_t *s, const char *name, double x, double y, double w,
                     double h) {
    return strcmp(s->name, name) == 0 && s->group == 0 && near(s->x, x) && near(s->y, y) &&
           near(s->w, w) && near(s->h, h);
}

static void test_span_layout_desk(void) {
    char json[1024];
    owe_span_slice_t s[8];
    snprintf(json, sizeof(json), DESK_MONITORS, "false");
    size_t n = layout(json, "[span]\ngroups = [[\"Lenovo A\", \"Lenovo B\"]]\n", s);
    CHECK(n == 2, "two slices for the portrait pair");
    CHECK(n == 2 && slice_is(&s[0], "DP-5", 0, 0, 0.5, 1), "left portrait is the left half");
    CHECK(n == 2 && slice_is(&s[1], "DP-4", 0.5, 0, 0.5, 1), "right portrait is the right half");
}

static void test_span_layout_names(void) {
    char json[1024];
    owe_span_slice_t s[8];
    snprintf(json, sizeof(json), DESK_MONITORS, "false");
    size_t n = layout(json, "[span]\ngroups = [[\"DP-5\", \"DP-4\"]]\n", s);
    CHECK(n == 2 && slice_is(&s[0], "DP-5", 0, 0, 0.5, 1) &&
              slice_is(&s[1], "DP-4", 0.5, 0, 0.5, 1),
          "connectors match like descriptions");
}

static void test_span_layout_missing_member(void) {
    char json[1024];
    owe_span_slice_t s[8];
    snprintf(json, sizeof(json), DESK_MONITORS, "true");
    CHECK(layout(json, "[span]\ngroups = [[\"Lenovo A\", \"Lenovo B\"]]\n", s) == 0,
          "a group with one monitor on draws nothing spanned");
}

static void test_span_layout_no_match(void) {
    char json[1024];
    owe_span_slice_t s[8];
    snprintf(json, sizeof(json), DESK_MONITORS, "false");
    CHECK(layout(json, "[span]\ngroups = [[\"X\", \"Y\"]]\n", s) == 0, "unknown names match nothing");
    CHECK(layout(json, "[render]\nfade_ms = 1\n", s) == 0, "no groups, no slices");
}

static void test_span_layout_mixed_scale(void) {
    owe_span_slice_t s[8];
    const char *json =
        "[{\"name\":\"A\",\"description\":\"\",\"x\":0,\"y\":0,\"width\":2880,\"height\":1620,"
        "\"scale\":1.5,\"transform\":0},"
        "{\"name\":\"B\",\"description\":\"\",\"x\":1920,\"y\":0,\"width\":1920,\"height\":1080,"
        "\"scale\":1,\"transform\":0}]";
    size_t n = layout(json, "[span]\ngroups = [[\"A\", \"B\"]]\n", s);
    CHECK(n == 2 && slice_is(&s[0], "A", 0, 0, 0.5, 1) && slice_is(&s[1], "B", 0.5, 0, 0.5, 1),
          "logical sizes, not buffer sizes, place the slices");
}

static void test_span_cover_uv(void) {
    float ou, ov, su, sv;
    owe_span_cover_uv(1920, 1080, 2160.0 / 1920.0, 0, 0, 0.5, 1, &ou, &ov, &su, &sv);
    CHECK(near(sv, 1) && near(ov, 0), "full height");
    CHECK(near(su, 0.316406) && near(ou, 0.183594), "left half of the centre crop");
    owe_span_cover_uv(1920, 1080, 2160.0 / 1920.0, 0.5, 0, 0.5, 1, &ou, &ov, &su, &sv);
    CHECK(near(su, 0.316406) && near(ou, 0.5), "right half starts at the middle");
}

static void test_span_json(void) {
    char json[1024], out[512];
    owe_span_slice_t s[8];
    snprintf(json, sizeof(json), DESK_MONITORS, "false");
    size_t n = layout(json, "[span]\ngroups = [[\"Lenovo A\", \"Lenovo B\"]]\n", s);
    CHECK(owe_span_json(s, n, out, sizeof(out)) == 0 &&
              strcmp(out, "{\"cmd\":\"span\",\"outputs\":["
                          "{\"name\":\"DP-5\",\"group\":0,\"x\":0,\"y\":0,\"w\":0.5,\"h\":1},"
                          "{\"name\":\"DP-4\",\"group\":0,\"x\":0.5,\"y\":0,\"w\":0.5,\"h\":1}]}") == 0,
          "span command lists each slice");
    CHECK(owe_span_json(s, 0, out, sizeof(out)) == 0 &&
              strcmp(out, "{\"cmd\":\"span\",\"outputs\":[]}") == 0,
          "no slices clears spanning");
    CHECK(owe_span_json(s, n, out, 40) != 0, "a short buffer fails");
}

static void test_theme_loop_for(void) {
    char dir[] = "/tmp/owe-loop-test-XXXXXX", path[512], loop[512];
    FILE *f;
    CHECK(mkdtemp(dir) != NULL, "mkdtemp");
    snprintf(path, sizeof(path), "%s/loops", dir);
    mkdir(path, 0700);
    snprintf(path, sizeof(path), "%s/loops/road.mp4", dir);
    f = fopen(path, "w");
    fclose(f);
    snprintf(path, sizeof(path), "%s/road.webp", dir);
    CHECK(owe_theme_loop_for(path, loop, sizeof(loop)) == 0, "a still finds its loop");
    snprintf(path, sizeof(path), "%s/loops/road.mp4", dir);
    CHECK(strcmp(loop, path) == 0, "the loop is loops/<stem>.mp4 beside the still");
    snprintf(path, sizeof(path), "%s/sky.webp", dir);
    CHECK(owe_theme_loop_for(path, loop, sizeof(loop)) != 0, "a still without a loop finds none");
    snprintf(path, sizeof(path), "%s/loops/road.mp4", dir);
    unlink(path);
    snprintf(path, sizeof(path), "%s/loops", dir);
    rmdir(path);
    rmdir(dir);
}

static void test_shell_reply_accepted(void) {
    CHECK(owed_shell_reply_accepted("ok"), "ok is accepted");
    CHECK(owed_shell_reply_accepted("ok\n"), "ok with newline is accepted");
    CHECK(owed_shell_reply_accepted(" ok \r\n"), "ok with whitespace is accepted");
    CHECK(owed_shell_reply_accepted(""), "empty reply is accepted");
    CHECK(owed_shell_reply_accepted(NULL), "null reply is accepted");
    CHECK(!owed_shell_reply_accepted("unknown"), "unknown is rejected");
    CHECK(!owed_shell_reply_accepted("unknown\n"), "unknown with newline is rejected");
    CHECK(!owed_shell_reply_accepted("error"), "error is rejected");
}

int main(void) {
    test_kind();
    test_trim();
    test_config_defaults();
    test_config_audio();
    test_config_load();
    test_config_multiline();
    test_config_span_default();
    test_config_span_single_line();
    test_config_span_multiline();
    test_config_span_invalid();
    test_config_span_json();
    test_span_layout_desk();
    test_span_layout_names();
    test_span_layout_missing_member();
    test_span_layout_no_match();
    test_span_layout_mixed_scale();
    test_span_cover_uv();
    test_span_json();
    test_theme_loop_for();
    test_shell_reply_accepted();
    if (failures == 0) {
        printf("all unit tests passed\n");
        return 0;
    }
    printf("%d failures\n", failures);
    return 1;
}
