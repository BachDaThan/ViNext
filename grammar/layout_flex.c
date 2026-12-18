#include "layout_flex.h"
#include <string.h>

static float clamp_dim(float v, float mn, float mx) {
    if (mn > 0.0f && v < mn) v = mn;
    if (mx > 0.0f && v > mx) v = mx;
    return v < 0.0f ? 0.0f : v;
}

void ui_tree_init(ui_tree_t *t) {
    if (!t) return;
    memset(t, 0, sizeof(*t));
}

int ui_add_node(ui_tree_t *t, int parent, ui_display_t display, float w, float h) {
    if (!t || t->count >= VN_UI_MAX_NODES) return -1;
    if (parent >= t->count) return -1;
    int id = t->count++;
    ui_node_t *n = &t->nodes[id];
    memset(n, 0, sizeof(*n));
    n->parent = (int16_t)parent;
    n->first_child = -1;
    n->next_sibling = -1;
    n->display = (uint8_t)display;
    n->justify = UI_JUST_START;
    n->align = UI_ALIGN_STRETCH;
    n->grid_cols = 1;
    n->width = w;
    n->height = h;
    n->flex_shrink = 1.0f;
    if (parent >= 0) {
        ui_node_t *p = &t->nodes[parent];
        if (p->first_child < 0) {
            p->first_child = (int16_t)id;
        } else {
            int c = p->first_child;
            while (t->nodes[c].next_sibling >= 0) c = t->nodes[c].next_sibling;
            t->nodes[c].next_sibling = (int16_t)id;
        }
    }
    return id;
}

static void solve_node(ui_tree_t *t, int id, float x, float y, float w, float h, int depth) {
    if (id < 0 || id >= t->count || depth > 32) return;
    ui_node_t *n = &t->nodes[id];
    n->out_x = x;
    n->out_y = y;
    n->out_w = clamp_dim(w, n->min_w, n->max_w);
    n->out_h = clamp_dim(h, n->min_h, n->max_h);

    int kids[VN_UI_MAX_NODES];
    int nk = 0;
    for (int c = n->first_child; c >= 0 && nk < VN_UI_MAX_NODES; c = t->nodes[c].next_sibling) {
        kids[nk++] = c;
    }
    if (nk == 0) return;

    float pad = n->padding;
    float gap = n->gap;
    float ix = n->out_x + pad;
    float iy = n->out_y + pad;
    float iw = n->out_w - 2.0f * pad; if (iw < 0.0f) iw = 0.0f;
    float ih = n->out_h - 2.0f * pad; if (ih < 0.0f) ih = 0.0f;

    if (n->display == UI_GRID) {
        int cols = n->grid_cols > 0 ? (int)n->grid_cols : 1;
        int rows = (nk + cols - 1) / cols;
        float cw = (iw - gap * (float)(cols - 1)) / (float)cols;
        if (cw < 0.0f) cw = 0.0f;
        float rh = (ih - gap * (float)(rows - 1)) / (float)rows;
        if (rh < 0.0f) rh = 0.0f;
        for (int i = 0; i < nk; i++) {
            ui_node_t *k = &t->nodes[kids[i]];
            int r = i / cols, col = i % cols;
            float kw = k->width >= 0.0f ? k->width : cw;
            float kh = k->height >= 0.0f ? k->height : rh;
            solve_node(t, kids[i], ix + (float)col * (cw + gap), iy + (float)r * (rh + gap), kw, kh, depth + 1);
        }
        return;
    }

    int is_row = (n->display == UI_FLEX_ROW);
    float main_avail = is_row ? iw : ih;
    float cross_avail = is_row ? ih : iw;
    float base[VN_UI_MAX_NODES];
    float sum_base = 0.0f, sum_grow = 0.0f, sum_shrink = 0.0f;
    for (int i = 0; i < nk; i++) {
        ui_node_t *k = &t->nodes[kids[i]];
        float b = is_row ? (k->width >= 0.0f ? k->width : 0.0f)
                         : (k->height >= 0.0f ? k->height : 0.0f);
        base[i] = b;
        sum_base += b;
        sum_grow += k->flex_grow;
        sum_shrink += k->flex_shrink;
    }
    float total_gap = gap * (float)(nk - 1);
    float rem = main_avail - sum_base - total_gap;
    float used_main = total_gap;
    for (int i = 0; i < nk; i++) {
        ui_node_t *k = &t->nodes[kids[i]];
        float sz = base[i];
        if (rem > 0.0f && sum_grow > 0.0f) sz += rem * (k->flex_grow / sum_grow);
        else if (rem < 0.0f && sum_shrink > 0.0f) sz += rem * (k->flex_shrink / sum_shrink);
        sz = is_row ? clamp_dim(sz, k->min_w, k->max_w) : clamp_dim(sz, k->min_h, k->max_h);
        base[i] = sz;
        used_main += sz;
    }

    float free_space = main_avail - used_main;
    if (free_space < 0.0f) free_space = 0.0f;
    float cur = is_row ? ix : iy;
    float step_gap = gap;
    if (n->justify == UI_JUST_CENTER) cur += free_space * 0.5f;
    else if (n->justify == UI_JUST_END) cur += free_space;
    else if (n->justify == UI_JUST_BETWEEN && nk > 1) step_gap += free_space / (float)(nk - 1);

    for (int i = 0; i < nk; i++) {
        ui_node_t *k = &t->nodes[kids[i]];
        float cspec = is_row ? k->height : k->width;
        float csz = (cspec >= 0.0f) ? cspec : (n->align == UI_ALIGN_STRETCH ? cross_avail : 0.0f);
        csz = is_row ? clamp_dim(csz, k->min_h, k->max_h) : clamp_dim(csz, k->min_w, k->max_w);
        float cpos = is_row ? iy : ix;
        if (n->align == UI_ALIGN_CENTER) cpos += (cross_avail - csz) * 0.5f;
        else if (n->align == UI_ALIGN_END) cpos += (cross_avail - csz);

        if (is_row) solve_node(t, kids[i], cur, cpos, base[i], csz, depth + 1);
        else solve_node(t, kids[i], cpos, cur, csz, base[i], depth + 1);
        cur += base[i] + step_gap;
    }
}

void ui_layout_solve(ui_tree_t *t, int root, float avail_w, float avail_h) {
    if (!t || root < 0 || root >= t->count) return;
    ui_node_t *r = &t->nodes[root];
    float rw = r->width >= 0.0f ? r->width : avail_w;
    float rh = r->height >= 0.0f ? r->height : avail_h;
    solve_node(t, root, 0.0f, 0.0f, rw, rh, 0);
}
