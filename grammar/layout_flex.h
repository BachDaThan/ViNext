#ifndef VINEXT_LAYOUT_FLEX_H
#define VINEXT_LAYOUT_FLEX_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Zero-Allocation Flexbox & CSS Grid UI Layout Solver
 *
 * Operates strictly on a caller-owned static tree of up to VN_UI_MAX_NODES nodes
 * (0 malloc, 0 recursion deeper than tree height). Supports:
 *  - Display modes: FLEX_ROW, FLEX_COL, GRID
 *  - flex_grow, flex_shrink, fixed width/height, min/max constraints
 *  - justify_content: START, CENTER, END, SPACE_BETWEEN
 *  - align_items: START, CENTER, END, STRETCH
 *  - padding, gap, grid_cols
 */

#define VN_UI_MAX_NODES 128

typedef enum {
    UI_FLEX_ROW = 0,
    UI_FLEX_COL = 1,
    UI_GRID     = 2
} ui_display_t;

typedef enum {
    UI_JUST_START   = 0,
    UI_JUST_CENTER  = 1,
    UI_JUST_END     = 2,
    UI_JUST_BETWEEN = 3
} ui_justify_t;

typedef enum {
    UI_ALIGN_START   = 0,
    UI_ALIGN_CENTER  = 1,
    UI_ALIGN_END     = 2,
    UI_ALIGN_STRETCH = 3
} ui_align_t;

typedef struct {
    int16_t  parent;
    int16_t  first_child;
    int16_t  next_sibling;
    uint8_t  display;
    uint8_t  justify;
    uint8_t  align;
    uint8_t  grid_cols;
    float    width, height;       /* < 0 means auto */
    float    min_w, max_w;        /* max <= 0 means unbounded */
    float    min_h, max_h;
    float    flex_grow;
    float    flex_shrink;
    float    padding;
    float    gap;
    /* Computed layout output */
    float    out_x, out_y, out_w, out_h;
} ui_node_t;

typedef struct {
    ui_node_t nodes[VN_UI_MAX_NODES];
    int       count;
} ui_tree_t;

void ui_tree_init(ui_tree_t *t);
int  ui_add_node(ui_tree_t *t, int parent, ui_display_t display, float w, float h);
void ui_layout_solve(ui_tree_t *t, int root, float avail_w, float avail_h);

#endif
