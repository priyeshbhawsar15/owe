#pragma once

#include <stdbool.h>
#include <stddef.h>

#define OWE_SPAN_MAX_GROUPS 4
#define OWE_SPAN_MAX_MEMBERS 8
#define OWE_SPAN_NAME_MAX 128

typedef struct owe_config {
    bool pause_fullscreen;
    bool pause_occupied_workspace;
    bool battery_poster;
    char battery_mode[16];
    int gif_fps;
    int gif_crf;
    int transcode_max_width;
    int transcode_max_height;
    int cache_max_mb;
    int fade_ms;
    bool render_audio;
    char blocklist[16][64];
    int blocklist_count;
    /* Monitors drawn as one picture, named by connector or description. */
    char span_groups[OWE_SPAN_MAX_GROUPS][OWE_SPAN_MAX_MEMBERS][OWE_SPAN_NAME_MAX];
    int span_group_size[OWE_SPAN_MAX_GROUPS];
    int span_group_count;
} owe_config_t;

void owe_config_defaults(owe_config_t *cfg);
int owe_config_load(owe_config_t *cfg, const char *path);
/* Span groups as a JSON array of arrays of strings. 0 on success. */
int owe_config_span_json(const owe_config_t *cfg, char *out, size_t len);
