#pragma once

// simple touch gesture detector, only 1-finger drag and 2-finger pinch-scale
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <assert.h>

typedef struct {
    int num;
    struct {
        uintptr_t id;
        float x, y;
    } tp[2];
} gesture_t;

typedef struct {
    bool drag;          // true if dx/dy is valid
    float dx, dy;       // 1-finger drag delta in pixels
    bool pinch;         // true if scale is valid
    float scale;        // 2-finger distance ratio (current / previous)
} gesture_result_t;

static float _gesture_dist(float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    return sqrtf(dx * dx + dy * dy);
}

static gesture_result_t gesture_handle_event(gesture_t* g, const sapp_event* ev) {
    assert(g && ev);
    gesture_result_t res = {0};
    res.scale = 1.0f;
    // touch cancelled or not a touch event?
    if (ev->type == SAPP_EVENTTYPE_TOUCHES_CANCELLED) {
        g->num = 0;
        return res;
    }
    if ((ev->type != SAPP_EVENTTYPE_TOUCHES_BEGAN) &&
        (ev->type != SAPP_EVENTTYPE_TOUCHES_MOVED) &&
        (ev->type != SAPP_EVENTTYPE_TOUCHES_ENDED))
    {
        return res;
    }

    // get current touches
    const sapp_touchpoint* tps[2] = {0};
    int num = 0;
    for (int i = 0; i < ev->num_touches; i++) {
        const sapp_touchpoint* tp = &ev->touches[i];
        if ((ev->type == SAPP_EVENTTYPE_TOUCHES_ENDED) && tp->changed) {
            continue;
        }
        if (num < 2) {
            tps[num] = tp;
        }
        num += 1;
    }
    if (num > 2) {
        // ignore gestures with 3 or more fingers
        num = 0;
    }
    // sort by identifier
    if ((num == 2) && (tps[0]->identifier > tps[1]->identifier)) {
        const sapp_touchpoint* tmp = tps[0];
        tps[0] = tps[1];
        tps[1] = tmp;
    }
    // make sure it's actually the same touches
    bool same = (num == g->num);
    for (int i = 0; i < num; i++) {
        same &= (tps[i]->identifier == g->tp[i].id);
    }
    if (same && (ev->type == SAPP_EVENTTYPE_TOUCHES_MOVED)) {
        if (num == 1) {
            // 1-finger drag
            res.drag = true;
            res.dx = tps[0]->pos_x - g->tp[0].x;
            res.dy = tps[0]->pos_y - g->tp[0].y;
        } else if (num == 2) {
            // 2-finger pinch
            const float d0 = _gesture_dist(g->tp[0].x, g->tp[0].y, g->tp[1].x, g->tp[1].y);
            const float d1 = _gesture_dist(tps[0]->pos_x, tps[0]->pos_y, tps[1]->pos_x, tps[1]->pos_y);
            if ((d0 > 1.0f) && (d1 > 1.0f)) {
                res.pinch = true;
                res.scale = d1 / d0;
            }
        }
    }
    g->num = num;
    for (int i = 0; i < num; i++) {
        g->tp[i].id = tps[i]->identifier;
        g->tp[i].x = tps[i]->pos_x;
        g->tp[i].y = tps[i]->pos_y;
    }
    return res;
}
