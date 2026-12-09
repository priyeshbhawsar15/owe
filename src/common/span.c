#include "span.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"

#include "yyjson.h"

typedef struct span_rect {
    const char *name;
    double x, y, w, h;
} span_rect_t;

static double number(yyjson_val *obj, const char *key, double fallback) {
    yyjson_val *v = yyjson_obj_get(obj, key);
    return yyjson_is_num(v) ? yyjson_get_num(v) : fallback;
}

/* The monitor's rectangle in Hyprland's logical layout. Its width and height
 * are the mode's pixels, so a rotated monitor swaps them and the scale divides
 * them; x and y are already logical. */
static bool monitor_rect(yyjson_val *monitors, const char *wanted, span_rect_t *out) {
    size_t idx, max;
    yyjson_val *monitor;
    yyjson_arr_foreach(monitors, idx, max, monitor) {
        const char *name = yyjson_get_str(yyjson_obj_get(monitor, "name"));
        const char *description = yyjson_get_str(yyjson_obj_get(monitor, "description"));
        double scale = number(monitor, "scale", 1);
        double w = number(monitor, "width", 0);
        double h = number(monitor, "height", 0);
        int transform = (int)number(monitor, "transform", 0);
        if (!name || yyjson_get_bool(yyjson_obj_get(monitor, "disabled"))) continue;
        if (strcmp(name, wanted) != 0 && (!description || strcmp(description, wanted) != 0))
            continue;
        if (scale <= 0) scale = 1;
        if (transform % 2) {
            double swap = w;
            w = h;
            h = swap;
        }
        out->name = name;
        out->x = number(monitor, "x", 0);
        out->y = number(monitor, "y", 0);
        out->w = w / scale;
        out->h = h / scale;
        return out->w > 0 && out->h > 0;
    }
    return false;
}

static bool already_placed(const owe_span_slice_t *out, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(out[i].name, name) == 0) return true;
    }
    return false;
}

size_t owe_span_layout(yyjson_val *monitors, const owe_config_t *cfg, owe_span_slice_t *out,
                       size_t cap) {
    size_t n = 0;
    if (!yyjson_is_arr(monitors) || !cfg || !out) return 0;
    for (int g = 0; g < cfg->span_group_count; g++) {
        span_rect_t rects[OWE_SPAN_MAX_MEMBERS];
        int found = 0;
        double left, top, right, bottom;
        for (int m = 0; m < cfg->span_group_size[g]; m++) {
            span_rect_t rect;
            if (!monitor_rect(monitors, cfg->span_groups[g][m], &rect)) continue;
            /* A monitor belongs to the first group that names it. */
            if (already_placed(out, n, rect.name)) continue;
            bool duplicate = false;
            for (int i = 0; i < found; i++) duplicate |= strcmp(rects[i].name, rect.name) == 0;
            if (!duplicate) rects[found++] = rect;
        }
        if (found < 2 || n + (size_t)found > cap) continue;
        left = rects[0].x;
        top = rects[0].y;
        right = rects[0].x + rects[0].w;
        bottom = rects[0].y + rects[0].h;
        for (int i = 1; i < found; i++) {
            if (rects[i].x < left) left = rects[i].x;
            if (rects[i].y < top) top = rects[i].y;
            if (rects[i].x + rects[i].w > right) right = rects[i].x + rects[i].w;
            if (rects[i].y + rects[i].h > bottom) bottom = rects[i].y + rects[i].h;
        }
        for (int i = 0; i < found; i++) {
            owe_span_slice_t *slice = &out[n++];
            snprintf(slice->name, sizeof(slice->name), "%s", rects[i].name);
            slice->group = g;
            slice->x = (rects[i].x - left) / (right - left);
            slice->y = (rects[i].y - top) / (bottom - top);
            slice->w = rects[i].w / (right - left);
            slice->h = rects[i].h / (bottom - top);
        }
    }
    return n;
}

void owe_span_cover_uv(int tex_w, int tex_h, double canvas_aspect, double x, double y, double w,
                       double h, float *off_u, float *off_v, float *scale_u, float *scale_v) {
    double su = 1.0, sv = 1.0;
    if (tex_w > 0 && tex_h > 0 && canvas_aspect > 0) {
        double src_aspect = (double)tex_w / (double)tex_h;
        if (canvas_aspect > src_aspect) {
            sv = src_aspect / canvas_aspect;
        } else {
            su = canvas_aspect / src_aspect;
        }
    }
    *off_u = (float)((1.0 - su) * 0.5 + x * su);
    *off_v = (float)((1.0 - sv) * 0.5 + y * sv);
    *scale_u = (float)(su * w);
    *scale_v = (float)(sv * h);
}

int owe_span_json(const owe_span_slice_t *slices, size_t n, char *out, size_t len) {
    size_t used = 0;
    int written = snprintf(out, len, "{\"cmd\":\"span\",\"outputs\":[");
    if (written < 0 || (size_t)written >= len) return -1;
    used = (size_t)written;
    for (size_t i = 0; i < n; i++) {
        char *name = owe_json_quote(slices[i].name);
        if (!name) return -1;
        written = snprintf(out + used, len - used,
                           "%s{\"name\":%s,\"group\":%d,\"x\":%.6g,\"y\":%.6g,\"w\":%.6g,\"h\":%.6g}",
                           i ? "," : "", name, slices[i].group, slices[i].x, slices[i].y,
                           slices[i].w, slices[i].h);
        free(name);
        if (written < 0 || (size_t)written >= len - used) return -1;
        used += (size_t)written;
    }
    written = snprintf(out + used, len - used, "]}");
    return written < 0 || (size_t)written >= len - used ? -1 : 0;
}
