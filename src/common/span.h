#pragma once

#include <stddef.h>

#include "config.h"

struct yyjson_val;

/* One monitor of an active span group: where it sits in the group's canvas,
 * the bounding box of the group's monitors in Hyprland's layout. */
typedef struct owe_span_slice {
    char name[64];     /* connector */
    int group;         /* index into the config's span groups */
    double x, y, w, h; /* 0..1 of the canvas */
} owe_span_slice_t;

/* Resolve the configured groups against Hyprland's `monitors` array. Only
 * groups with at least two monitors present and enabled produce slices.
 * Returns the number of slices written to out. */
size_t owe_span_layout(struct yyjson_val *monitors, const owe_config_t *cfg,
                       owe_span_slice_t *out, size_t cap);

/* Shader uv offset and scale for a tex_w x tex_h image cropped to cover a
 * canvas of aspect canvas_aspect (width / height), narrowed to the slice. */
void owe_span_cover_uv(int tex_w, int tex_h, double canvas_aspect, double x, double y, double w,
                       double h, float *off_u, float *off_v, float *scale_u, float *scale_v);

/* The renderer's span command for these slices; no slices clears spanning.
 * Returns 0 on success. */
int owe_span_json(const owe_span_slice_t *slices, size_t n, char *out, size_t len);
