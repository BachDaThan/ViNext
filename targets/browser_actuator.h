/*
 * ViNext v14.0 — Safe Browser & WebMCP Actuator.
 *
 * Two fused duties over an HTML/DOM snapshot (the actuator consumes
 * DOM text; it never opens sockets in this repo — the WebMCP bridge
 * feeds it the snapshot the host page produced):
 *
 * 1. Set-of-Mark + TOON compression: interactive elements become a
 *    numbered mark table `[marks|role|text|extra]`; visible prose
 *    collapses under a `[text]` header; every attribute that is not
 *    action-relevant (style, class, ids, scripts, meta, comments) is
 *    stripped. Measured goal: >75% byte/token reduction on realistic
 *    pages (C1 guard in tests).
 *
 * 2. DOM Prompt-Injection Firewall: hidden instruction channels are
 *    ISOLATED (never emitted) — `display:none`, `visibility:hidden`,
 *    the `hidden` attribute, zero-size (`font-size:0`) and fully
 *    transparent (`opacity:0`) styles, text whose color equals its
 *    background, and `<meta>` override directives. Directive phrases
 *    inside an isolated channel bump injected_blocks; directive
 *    phrases in VISIBLE text are counted (directive_hits) and raise
 *    the verdict to SUSPICIOUS — flagged, not silently rewritten.
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Ship raw DOM to the model: REJECTED — token cost, and hidden
 *      injection channels go straight into the prompt.
 *   2. External headless browser render + screenshot OCR: REJECTED —
 *      heavyweight, nondeterministic, needs a GPU/display, unusable
 *      inside the 0-malloc capsule budget.
 *   3. Single-pass static DOM compression + hidden-channel firewall
 *      (CHOSEN): one CPU pass, fixed state (<= 8 KiB), deterministic,
 *      fail-closed on over-cap output, exactly the same decision the
 *      SoM actuator of v10 made for OS windows, now for web pages.
 *
 * Factions: Ascetics (no heap, bounded lookahead, static tables),
 * Expansionists (6 interactive roles, entity decoding, both hex and
 * rgb() colors), Wardens (isolated channels never leak, over-cap =
 * BA_E_TRUNC, hostile verdicts are explicit), Synthesists (TOON table
 * matches the mcp/server.mjs encoder style; plugs into MCP as
 * vinext_browser_act).
 */
#ifndef VINEXT_BROWSER_ACTUATOR_H
#define VINEXT_BROWSER_ACTUATOR_H

#include <stddef.h>
#include <stdint.h>

#define BA_MAX_LOOKAHEAD   256u   /* bound per tag scan                  */
#define BA_TEXT_MAX        64u    /* per-mark text cap                   */
#define BA_EXTRA_MAX       48u    /* href/alt/placeholder cap            */
#define BA_STATE_BUDGET    8192u

enum {
    BA_OK       =  0,
    BA_E_ARG    = -1,
    BA_E_TRUNC  = -2,   /* compressed output exceeded cap: fail-closed */
    BA_E_ARG_BIG= -3    /* input above BA_MAX_INPUT                    */
};

/* verdicts */
enum { BA_CLEAN = 0, BA_SUSPICIOUS = 1, BA_HOSTILE = 2 };

/* isolated-channel reason codes (appear as [ISOLATED:HIDDEN:<n>]) */
enum {
    BA_HID_DISPLAY_NONE = 0,
    BA_HID_VISIBILITY,
    BA_HID_ATTR,
    BA_HID_ZERO_FONT,
    BA_HID_OPACITY,
    BA_HID_SAME_COLOR,
    BA_HID_META,
    BA_HID_COUNT
};

typedef struct {
    uint32_t marks;              /* SoM rows emitted                    */
    uint32_t tags_stripped;
    uint32_t attrs_dropped;
    uint64_t in_bytes;
    uint64_t out_bytes;
    uint32_t reduction_x1000;    /* (1 - out/in)*1000, 0 when in==0     */
    uint32_t hidden_hits[BA_HID_COUNT];
    uint32_t hidden_total;
    uint32_t meta_hits;          /* meta tags dropped                   */
    uint32_t meta_override_hits; /* http-equiv / directive metas        */
    uint32_t injected_blocks;    /* directive phrases inside hidden channels */
    uint32_t directive_hits;     /* directive phrases in visible text   */
    uint8_t  verdict;            /* BA_CLEAN / SUSPICIOUS / HOSTILE     */
} ba_report_t;

/* Compress `html[0..n)` into the SoM+TOON form, running the firewall
 * on the way. One pass, fixed state, 0 malloc / 0 float. Returns
 * BA_OK, BA_E_ARG / BA_E_ARG_BIG / BA_E_TRUNC (fail-closed: `out`
 * holds the safe prefix, caller must reject the whole record). */
int ba_dom_compress(const char *html, size_t n, char *out, size_t cap,
                    ba_report_t *rep);

/* Firewall-only scan of plain text (no HTML): counts directive
 * phrases. Used by vinext_browser_act when the caller supplies
 * rendered text instead of HTML. */
int ba_inject_scan(const char *text, size_t n, ba_report_t *rep);

#define BA_MAX_INPUT (1u << 20)

#endif /* VINEXT_BROWSER_ACTUATOR_H */
