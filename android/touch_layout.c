#include "demo.h"

#include <math.h>

static gw_box centered(float x, float y, float w, float h) {
    return (gw_box){x - .5f * w, y - .5f * h, w, h};
}

static float cy(gw_box b) {
    return b.y + .5f * b.h;
}

static float cx(gw_box b) {
    return b.x + .5f * b.w;
}

static void header(gw_layout *l, gw_control **buttons, float hit) {
    float edge = fminf(l->footer.x, .25f * hit);
    float right = l->width - edge;
    float height = fmaxf(buttons[GW_EXIT]->rect.h, hit);
    float y = fmaxf(cy(buttons[GW_EXIT]->rect), .5f * height);
    float volume = fminf(fmaxf(l->volume.w + .4f * hit, 1.8f * hit), l->width * .32f);
    float limit = right - 2 * height - volume;
    float design = fminf(limit - edge, fmaxf(2.65f * hit, buttons[GW_SWITCH]->rect.w));
    buttons[GW_SWITCH]->rect = (gw_box){edge, y - .5f * height, design, height};
    buttons[GW_MOTION]->rect = centered(right - 1.5f * height, y, height, height);
    buttons[GW_EXIT]->rect = centered(right - .5f * height, y, height, height);
    buttons[GW_VOLUME]->rect = centered(limit + .5f * volume, y, volume, height);
    l->volume = centered(limit + .5f * volume, y, volume - .4f * hit, l->volume.h);
}

static void queue(gw_layout *l, gw_control **buttons, float hit) {
    gw_box *q = &buttons[GW_QUEUE]->rect;
    float height = fmaxf(q->h, hit);
    float width = fmaxf(q->w, hit * 1.7f);
    float start = fminf(q->y, l->height - hit - height);
    *q = (gw_box){l->footer.x + l->footer.w - width, start, width, height};
    l->footer.y = start;
    l->footer.h = l->height - start;
    for (int i = 0; i < l->visible; i++) {
        gw_box *card = &l->cards[i], *cover = &l->covers[i];
        card->y = start + height;
        card->h = l->height - card->y;
        float gap = fminf(5 * l->scale, card->h * .08f);
        float label = l->portrait ? fminf(.48f * hit, card->h * .33f) : gap;
        float side = fminf(cover->w, card->h - gap - label);
        float x = l->portrait ? cx(*card) - side * .5f : card->x;
        *cover = (gw_box){x, card->y + gap, side, side};
    }
    for (int i = 0; i < l->n; i++) {
        gw_control *c = l->control + i;
        if (c->action == GW_PLAY) {
            c->rect = l->cards[c->slot - 1];
        }
    }
}

static void transport(gw_layout *l, gw_control **buttons, float hit) {
    float radius = fmaxf(hit, l->dial.w) * .5f;
    float half = radius + 2 * hit;
    float center = fmaxf(half, fminf(l->width - half, cx(l->dial)));
    float y = fminf(l->footer.y - radius, cy(l->dial));
    l->dial = centered(center, y, l->dial.w, l->dial.h);
    buttons[GW_TOGGLE]->rect = centered(center, y, 2 * radius, 2 * radius);
    float room = fminf(center, l->width - center) - .5f * hit;
    float far = fminf(room, fmaxf(cx(buttons[GW_REPEAT]->rect) - center, radius + 1.5f * hit));
    float near = fminf(far - hit, fmaxf(cx(buttons[GW_FORWARD]->rect) - center, radius + .5f * hit));
    buttons[GW_REPEAT]->rect = centered(center + far, y, hit, hit);
    buttons[GW_FORWARD]->rect = centered(center + near, y, hit, hit);
    buttons[GW_PREVIOUS]->rect = centered(center - near, y, hit, hit);
    buttons[GW_SHUFFLE]->rect = centered(center - far, y, hit, hit);
}

static void seek(gw_layout *l, gw_control **buttons, float hit) {
    gw_box *seek = &buttons[GW_SEEK]->rect;
    float header_end = buttons[GW_EXIT]->rect.y + buttons[GW_EXIT]->rect.h;
    float end = buttons[GW_TOGGLE]->rect.y;
    float y = fminf(cy(l->track), end - .23f * hit);
    float start = fminf(seek->y, end - hit);
    start = fmaxf(header_end + hit, start);
    l->line += y - cy(l->track);
    l->track.y = y - .5f * l->track.h;
    seek->y = start;
    seek->h = end - start;
    if (buttons[GW_LIKE]) {
        gw_box *like = &buttons[GW_LIKE]->rect;
        float x = fminf(cx(*like), l->width - .5f * hit);
        float y_like = fmaxf(header_end + .5f * hit, fminf(cy(*like), start - .5f * hit));
        *like = centered(x, y_like, hit, hit);
        if (l->byline.x + l->byline.w > like->x) {
            float loss = l->byline.x + l->byline.w - like->x;
            l->byline.x += l->portrait ? loss : 0;
            l->byline.w -= l->portrait ? 2 * loss : loss;
        }
    }
}

static void studio_light(const gw_layout *l, gw_control **buttons, float hit) {
    if (!buttons[GW_ADJUST]) {
        return;
    }
    // The optical wheel keeps its authored diameter. A compact portrait
    // viewport can bring its expanded touch target against the seek rail.
    gw_box *b = &buttons[GW_ADJUST]->rect;
    float side = fmaxf(hit, b->w);
    float half = side * .5f;
    float x = fmaxf(half, fminf(l->width - half, cx(*b)));
    float end = l->portrait ? buttons[GW_SEEK]->rect.y : l->footer.y;
    float y = fmaxf(half, fminf(end - half, cy(*b)));
    *b = centered(x, y, side, side);
}

void demo_touch_layout(gw_layout *l, float density) {
    gw_control *buttons[GW_ADJUST + 1] = {0};
    for (int i = 0; i < l->n; i++) {
        buttons[l->control[i].action] = l->control + i;
    }
    float hit = fminf(48 * density, fminf(l->height / 6.65f, (l->width - l->dial.w) / 4.3f));
    header(l, buttons, hit);
    queue(l, buttons, hit);
    transport(l, buttons, hit);
    seek(l, buttons, hit);
    studio_light(l, buttons, hit);
}
