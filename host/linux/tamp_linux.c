/* Thin Linux X11 + Cairo/Pango Host implementing the Carafe 4-Primitive ABI.
 * Supports interactive X11 desktop window, `--smoke` headless verification, and `--shot` PNG.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#include <pango/pangocairo.h>

/* Sidra exports provided by tamp (`src/main.sdr`) */
extern void tamp_linux_set_modifiers(int32_t mods);
extern int32_t tamp_host_modifiers(void);
extern void __sidra_carafe_boot(void);
extern void carafe_init(double w, double h, void *fv);
extern uint8_t carafe_step_frame(double w, double h, void *fv);
extern void carafe_pointer_move(double x, double y, void *fv);
extern void carafe_pointer_drag(double x, double y, void *fv);
extern void carafe_pointer_down(double x, double y, void *fv);
extern void carafe_pointer_up(double x, double y, void *fv);
extern void carafe_scroll_wheel(double x, double y, double dx, double dy, void *fv);
extern void carafe_key_down(const char *key, uint8_t shift, uint8_t cmd, void *fv);
extern void carafe_text_input(const char *txt, void *fv);
extern void carafe_ime_preedit(const char *pre, void *fv);
extern void carafe_ime_commit(const char *txt, void *fv);
extern void carafe_blur(void *fv);
extern void carafe_on_timer(int32_t timerId, void *fv);
extern void carafe_on_clipboard(const char *txt, void *fv);
extern void carafe_on_path_dialog(int32_t reqId, const char *path, int32_t isLast, const char *err, void *fv);
extern uint8_t carafe_on_open_file_path(const char *path, void *fv);
extern uint8_t carafe_on_menu_action(int32_t actionId, void *fv);
extern void carafe_set_system_dark(uint8_t dark, void *fv);

/* Captured frame display list */
static int32_t *g_ops = NULL;
static int32_t g_op_count = 0, g_op_cap = 0;
static float *g_f32s = NULL;
static int32_t g_f32_count = 0, g_f32_cap = 0;
static int32_t *g_i32s = NULL;
static int32_t g_i32_count = 0, g_i32_cap = 0;
static char **g_strs = NULL;
static int32_t g_str_count = 0, g_str_cap = 0;
static uint32_t g_bg_color = 0x111317FFu;
static int g_redraw_needed = 1;
static char *g_clipboard = NULL;

/* Offscreen scratch Cairo/Pango context for exact text measurement */
static cairo_surface_t *g_measure_surf = NULL;
static cairo_t *g_measure_cr = NULL;

static void ensure_measure_ctx(void) {
    if (!g_measure_cr) {
        g_measure_surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 16, 16);
        g_measure_cr = cairo_create(g_measure_surf);
    }
}

static PangoFontDescription *make_font_desc(int32_t familyId, float sizePx, int32_t weight) {
    PangoFontDescription *desc = pango_font_description_new();
    const char *fam = (familyId == 1) ? "monospace" : "sans-serif";
    pango_font_description_set_family(desc, fam);
    pango_font_description_set_absolute_size(desc, (double)(sizePx > 1.0f ? sizePx : 12.0f) * PANGO_SCALE);
    PangoWeight pw = PANGO_WEIGHT_NORMAL;
    if (weight >= 700) pw = PANGO_WEIGHT_BOLD;
    else if (weight >= 600) pw = PANGO_WEIGHT_SEMIBOLD;
    else if (weight >= 500) pw = PANGO_WEIGHT_MEDIUM;
    pango_font_description_set_weight(desc, pw);
    return desc;
}

float carafe_host_measure_text(const char *text, int32_t fontFamilyId, float sizePx, int32_t weight) {
    if (!text || !text[0]) return 0.0f;
    ensure_measure_ctx();
    PangoLayout *layout = pango_cairo_create_layout(g_measure_cr);
    PangoFontDescription *desc = make_font_desc(fontFamilyId, sizePx, weight);
    pango_layout_set_font_description(layout, desc);
    pango_layout_set_text(layout, text, -1);
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(layout, &pw, &ph);
    pango_font_description_free(desc);
    g_object_unref(layout);
    return (float)pw;
}

void carafe_host_present(
    const void *ops_arr, int32_t op_count,
    const void *f32s_arr, int32_t f32_count,
    const void *i32s_arr, int32_t i32_count,
    const void *strs_arr, int32_t str_count,
    int32_t bg_color
) {
    const int32_t *src_ops = (const int32_t *)((const char *)ops_arr + 8);
    const float *src_f32 = (const float *)((const char *)f32s_arr + 8);
    const int32_t *src_i32 = (const int32_t *)((const char *)i32s_arr + 8);
    const char *const *src_strs = (const char *const *)((const char *)strs_arr + 8);

    if (op_count > g_op_cap) {
        g_op_cap = op_count * 2 + 256;
        g_ops = (int32_t *)realloc(g_ops, (size_t)g_op_cap * sizeof(int32_t));
    }
    if (op_count > 0) memcpy(g_ops, src_ops, (size_t)op_count * sizeof(int32_t));
    g_op_count = op_count;

    if (f32_count > g_f32_cap) {
        g_f32_cap = f32_count * 2 + 1024;
        g_f32s = (float *)realloc(g_f32s, (size_t)g_f32_cap * sizeof(float));
    }
    if (f32_count > 0) memcpy(g_f32s, src_f32, (size_t)f32_count * sizeof(float));
    g_f32_count = f32_count;

    if (i32_count > g_i32_cap) {
        g_i32_cap = i32_count * 2 + 256;
        g_i32s = (int32_t *)realloc(g_i32s, (size_t)g_i32_cap * sizeof(int32_t));
    }
    if (i32_count > 0) memcpy(g_i32s, src_i32, (size_t)i32_count * sizeof(int32_t));
    g_i32_count = i32_count;

    for (int32_t i = 0; i < g_str_count; i++) free(g_strs[i]);
    if (str_count > g_str_cap) {
        g_str_cap = str_count * 2 + 128;
        g_strs = (char **)realloc(g_strs, (size_t)g_str_cap * sizeof(char *));
    }
    for (int32_t i = 0; i < str_count; i++) {
        const void *sp = src_strs[i];
        int64_t slen = 0;
        if (sp) memcpy(&slen, sp, 8);
        if (slen < 0) slen = 0;
        char *copy = (char *)malloc((size_t)slen + 1);
        if (slen > 0 && sp) memcpy(copy, (const char *)sp + 8, (size_t)slen);
        copy[slen] = '\0';
        g_strs[i] = copy;
    }
    g_str_count = str_count;
    g_bg_color = (uint32_t)bg_color;
}

static void rounded_rect_path(cairo_t *cr, double x, double y, double w, double h, double r) {
    if (r <= 0.1) {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    double mr = fmin(r, fmin(w, h) * 0.5);
    const double pi = 3.14159265358979323846;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - mr, y + mr, mr, -pi * 0.5, 0.0);
    cairo_arc(cr, x + w - mr, y + h - mr, mr, 0.0, pi * 0.5);
    cairo_arc(cr, x + mr, y + h - mr, mr, pi * 0.5, pi);
    cairo_arc(cr, x + mr, y + mr, mr, pi, pi * 1.5);
    cairo_close_path(cr);
}

static void render_frame_cairo(cairo_t *cr, double w, double h) {
    double bgR = ((g_bg_color >> 24) & 0xFF) / 255.0;
    double bgG = ((g_bg_color >> 16) & 0xFF) / 255.0;
    double bgB = ((g_bg_color >> 8) & 0xFF) / 255.0;
    cairo_set_source_rgba(cr, bgR, bgG, bgB, 1.0);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_fill(cr);

    int32_t fi = 0, ii = 0;
    for (int32_t oi = 0; oi < g_op_count; oi++) {
        int32_t op = g_ops[oi];
        if (op == 1 && fi + 22 <= g_f32_count) {
            /* OP_QUAD */
            float x = g_f32s[fi + 0], y = g_f32s[fi + 1], qw = g_f32s[fi + 2], qh = g_f32s[fi + 3];
            float r = g_f32s[fi + 4], g = g_f32s[fi + 5], b = g_f32s[fi + 6], a = g_f32s[fi + 7];
            float br = g_f32s[fi + 8], bg = g_f32s[fi + 9], bb = g_f32s[fi + 10], ba = g_f32s[fi + 11];
            float bt = g_f32s[fi + 12], bri = g_f32s[fi + 13], bbo = g_f32s[fi + 14], bl = g_f32s[fi + 15];
            float rad = g_f32s[fi + 16], flags = g_f32s[fi + 17];
            float cx = g_f32s[fi + 18], cy = g_f32s[fi + 19], cw = g_f32s[fi + 20], ch = g_f32s[fi + 21];
            fi += 22;
            if (flags < -2.5f) continue; /* shadow quad skip on software fallback */
            cairo_save(cr);
            if (cw > 0.0f && ch > 0.0f) {
                cairo_rectangle(cr, cx, cy, cw, ch);
                cairo_clip(cr);
            }
            if (a > 0.001f) {
                rounded_rect_path(cr, x, y, qw, qh, rad);
                cairo_set_source_rgba(cr, r, g, b, a);
                cairo_fill(cr);
            }
            if (ba > 0.001f && (bt > 0 || bri > 0 || bbo > 0 || bl > 0)) {
                cairo_set_source_rgba(cr, br, bg, bb, ba);
                if (bt > 0 && bri > 0 && bbo > 0 && bl > 0 && fabsf(bt - bl) < 0.01f) {
                    rounded_rect_path(cr, x + 0.5, y + 0.5, fmax(0.0, qw - 1.0), fmax(0.0, qh - 1.0), rad);
                    cairo_set_line_width(cr, bt);
                    cairo_stroke(cr);
                } else {
                    if (bt > 0) { cairo_rectangle(cr, x, y, qw, bt); cairo_fill(cr); }
                    if (bbo > 0) { cairo_rectangle(cr, x, y + qh - bbo, qw, bbo); cairo_fill(cr); }
                    if (bl > 0) { cairo_rectangle(cr, x, y, bl, qh); cairo_fill(cr); }
                    if (bri > 0) { cairo_rectangle(cr, x + qw - bri, y, bri, qh); cairo_fill(cr); }
                }
            }
            cairo_restore(cr);
        } else if (op == 2 && fi + 13 <= g_f32_count && ii + 3 <= g_i32_count) {
            /* OP_TEXT */
            float x = g_f32s[fi + 0], y = g_f32s[fi + 1], sz = g_f32s[fi + 3];
            float r = g_f32s[fi + 4], g = g_f32s[fi + 5], b = g_f32s[fi + 6], a = g_f32s[fi + 7];
            float cx = g_f32s[fi + 8], cy = g_f32s[fi + 9], cw = g_f32s[fi + 10], ch = g_f32s[fi + 11];
            int32_t sidx = g_i32s[ii + 0], fam = g_i32s[ii + 1], wt = g_i32s[ii + 2];
            fi += 13; ii += 3;
            if (sidx >= 0 && sidx < g_str_count && g_strs[sidx] && g_strs[sidx][0]) {
                cairo_save(cr);
                if (cw > 0.0f && ch > 0.0f) {
                    cairo_rectangle(cr, cx, cy, cw, ch);
                    cairo_clip(cr);
                }
                PangoLayout *layout = pango_cairo_create_layout(cr);
                PangoFontDescription *desc = make_font_desc(fam, sz, wt);
                pango_layout_set_font_description(layout, desc);
                pango_layout_set_text(layout, g_strs[sidx], -1);
                cairo_set_source_rgba(cr, r, g, b, a);
                cairo_move_to(cr, x, y);
                pango_cairo_show_layout(cr, layout);
                pango_font_description_free(desc);
                g_object_unref(layout);
                cairo_restore(cr);
            }
        } else if (op == 3 && fi + 13 <= g_f32_count) {
            /* OP_LINE */
            float x1 = g_f32s[fi + 0], y1 = g_f32s[fi + 1], x2 = g_f32s[fi + 2], y2 = g_f32s[fi + 3];
            float th = g_f32s[fi + 4];
            float r = g_f32s[fi + 5], g = g_f32s[fi + 6], b = g_f32s[fi + 7], a = g_f32s[fi + 8];
            float cx = g_f32s[fi + 9], cy = g_f32s[fi + 10], cw = g_f32s[fi + 11], ch = g_f32s[fi + 12];
            fi += 13;
            cairo_save(cr);
            if (cw > 0.0f && ch > 0.0f) {
                cairo_rectangle(cr, cx, cy, cw, ch);
                cairo_clip(cr);
            }
            cairo_set_source_rgba(cr, r, g, b, a);
            cairo_set_line_width(cr, th > 0.5f ? th : 1.0f);
            cairo_move_to(cr, x1, y1);
            cairo_line_to(cr, x2, y2);
            cairo_stroke(cr);
            cairo_restore(cr);
        } else if (op == 4 && fi + 14 <= g_f32_count && ii + 1 <= g_i32_count) {
            fi += 14; ii += 1;
        } else if (op == 5 && ii + 4 <= g_i32_count) {
            ii += 4;
        } else if (op == 6 && fi + 20 <= g_f32_count && ii + 6 <= g_i32_count) {
            fi += 20; ii += 6;
        } else if (op == 7 && fi + 13 <= g_f32_count && ii + 2 <= g_i32_count) {
            /* OP_ICON: crisp fallback indicator */
            float x = g_f32s[fi + 0], y = g_f32s[fi + 1], sz = g_f32s[fi + 2];
            float r = g_f32s[fi + 4], g = g_f32s[fi + 5], b = g_f32s[fi + 6], a = g_f32s[fi + 7];
            fi += 13; ii += 2;
            cairo_save(cr);
            cairo_set_source_rgba(cr, r, g, b, a * 0.85);
            cairo_arc(cr, x + sz * 0.5, y + sz * 0.5, fmax(2.0, sz * 0.22), 0, 6.2831853);
            cairo_fill(cr);
            cairo_restore(cr);
        } else if (op == 8 && fi + 4 <= g_f32_count) {
            fi += 4;
        } else {
            break;
        }
    }
}

/* Host ABI callbacks */
int32_t carafe_host_present_scroll(float cx, float cy, float cw, float ch, float dy, float ty, int32_t inOv) {
    (void)cx; (void)cy; (void)cw; (void)ch; (void)dy; (void)ty; (void)inOv;
    return 0;
}
int32_t carafe_host_present_elastic_scroll(float cx, float cy, float cw, float ch, float dy, float ty, int32_t inOv, const void *b, int32_t bc, float td) {
    (void)cx; (void)cy; (void)cw; (void)ch; (void)dy; (void)ty; (void)inOv; (void)b; (void)bc; (void)td;
    return 0;
}
void carafe_host_set_cursor(const char *cursor) { (void)cursor; }
void carafe_host_focus_ime(int32_t id, const char *t, float x, float y, float w, float h, const char *hint) {
    (void)id; (void)t; (void)x; (void)y; (void)w; (void)h; (void)hint;
}
void carafe_host_blur_ime(void) {}
void carafe_host_http_send(int32_t id, const char *m, const char *u, const char *h, const char *b) { (void)id;(void)m;(void)u;(void)h;(void)b; }
void carafe_host_http_send_bytes(int32_t id, const char *m, const char *u, const char *h, const void *b, int32_t n) { (void)id;(void)m;(void)u;(void)h;(void)b;(void)n; }
void carafe_host_http_send_file_slice(int32_t id, const char *m, const char *u, const char *h, int32_t f, int32_t o, int32_t n) { (void)id;(void)m;(void)u;(void)h;(void)f;(void)o;(void)n; }
void carafe_host_http_abort(int32_t id) { (void)id; }
void carafe_host_file_close(int32_t id) { (void)id; }
const char *carafe_host_file_path(int32_t id) { (void)id; return ""; }
void carafe_host_sse_open(int32_t id, const char *u) { (void)id; (void)u; }
void carafe_host_sse_close(int32_t id) { (void)id; }
void carafe_host_timer_start(int32_t id, int32_t ms, int32_t rep) { (void)id; (void)ms; (void)rep; }
void carafe_host_timer_stop(int32_t id) { (void)id; }
void carafe_host_clipboard_write(const char *text) {
    free(g_clipboard);
    g_clipboard = text ? strdup(text) : NULL;
}
void carafe_host_clipboard_write_rich(const char *plain, const char *html) {
    (void)html;
    carafe_host_clipboard_write(plain);
}
void carafe_host_clipboard_read(void) {
    carafe_on_clipboard(g_clipboard ? g_clipboard : "", NULL);
}
void carafe_host_open_url(const char *url) { (void)url; }
void carafe_host_request_redraw(void) { g_redraw_needed = 1; }
int32_t carafe_host_reduced_motion(void) { return 0; }
int32_t carafe_host_dark_mode(void) { return 1; }
int32_t carafe_host_native_input_edit_menu(void) { return 0; }
int32_t carafe_host_modifiers(void) { return tamp_host_modifiers(); }
const char *carafe_host_system_locale(void) { return "en-US"; }
void carafe_host_pick_files(int32_t id, const char *a, int32_t m, int32_t mb) { (void)id;(void)a;(void)m;(void)mb; }

static void linux_run_path_dialog(int32_t reqId, const char *cmd) {
    FILE *fp = popen(cmd, "r");
    if (!fp) {
        carafe_on_path_dialog(reqId, "", 1, "dialog unavailable", NULL);
        g_redraw_needed = 1;
        return;
    }
    char lines[64][4096];
    int count = 0;
    while (count < 64 && fgets(lines[count], sizeof(lines[count]), fp)) {
        size_t len = strlen(lines[count]);
        while (len > 0 && (lines[count][len - 1] == '\n' || lines[count][len - 1] == '\r')) {
            lines[count][--len] = '\0';
        }
        if (len > 0) count++;
    }
    int rc = pclose(fp);
    if (rc != 0 || count == 0) {
        carafe_on_path_dialog(reqId, "", 1, "cancelled", NULL);
    } else {
        for (int i = 0; i < count; i++) {
            carafe_on_path_dialog(reqId, lines[i], (i + 1 == count) ? 1 : 0, "", NULL);
        }
    }
    g_redraw_needed = 1;
}

void carafe_host_open_path_dialog(int32_t reqId, const char *title, int32_t flags) {
    (void)title;
    int multiple = (flags & 1) != 0;
    int dirsOnly = (flags & 2) != 0;
    if (dirsOnly) {
        linux_run_path_dialog(reqId, "zenity --file-selection --directory 2>/dev/null || kdialog --getexistingdirectory . 2>/dev/null");
    } else if (multiple) {
        linux_run_path_dialog(reqId, "zenity --file-selection --multiple --separator='\n' 2>/dev/null || kdialog --getopenfilename . --multiple --separate-output 2>/dev/null");
    } else {
        linux_run_path_dialog(reqId, "zenity --file-selection 2>/dev/null || kdialog --getopenfilename . 2>/dev/null");
    }
}

void carafe_host_save_path_dialog(int32_t reqId, const char *title, const char *suggestedName) {
    (void)title; (void)suggestedName;
    linux_run_path_dialog(reqId, "zenity --file-selection --save --confirm-overwrite 2>/dev/null || kdialog --getsavefilename . 2>/dev/null");
}

void carafe_host_add_menu_item(const char *m, const char *i, const char *k, int32_t mod, int32_t id) {
    (void)m; (void)i; (void)k; (void)mod; (void)id;
}
void carafe_host_set_file_drop(int32_t e, int32_t mb) { (void)e; (void)mb; }
void carafe_host_upload_image(const char *u, const char *b) { (void)u; (void)b; }
void carafe_host_configure_font_slot(int32_t f, const char *n, float s, int32_t w, int32_t b) { (void)f;(void)n;(void)s;(void)w;(void)b; }
void carafe_host_invalidate_fonts(void) {}
void carafe_host_window_action(int32_t action) { (void)action; }
void carafe_host_set_window_appearance(int32_t dark, int32_t bgRgba) { (void)dark; (void)bgRgba; }

static const char *map_keysym(KeySym ks) {
    switch (ks) {
        case XK_BackSpace: return "Backspace";
        case XK_Delete: return "Delete";
        case XK_Return: case XK_KP_Enter: return "Enter";
        case XK_Tab: case XK_ISO_Left_Tab: return "Tab";
        case XK_Escape: return "Escape";
        case XK_Left: return "ArrowLeft";
        case XK_Right: return "ArrowRight";
        case XK_Up: return "ArrowUp";
        case XK_Down: return "ArrowDown";
        case XK_Home: return "Home";
        case XK_End: return "End";
        case XK_Page_Up: return "PageUp";
        case XK_Page_Down: return "PageDown";
        default: return NULL;
    }
}

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    __sidra_carafe_boot();

    const char *shotPath = NULL;
    int smokeMode = 0;
    double winW = 1160.0, winH = 760.0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shotPath = argv[++i];
        else if (strcmp(argv[i], "--smoke") == 0) smokeMode = 1;
        else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) winW = atof(argv[++i]);
        else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) winH = atof(argv[++i]);
    }

    carafe_set_system_dark(1, NULL);
    carafe_init(winW, winH, NULL);
    carafe_step_frame(winW, winH, NULL);

    if (smokeMode) {
        if (g_op_count <= 0) {
            fprintf(stderr, "tamp --smoke: expected ops > 0, got %d\n", g_op_count);
            return 1;
        }
        uint8_t idle = carafe_step_frame(winW, winH, NULL);
        if (idle != 0) {
            fprintf(stderr, "tamp --smoke: expected 0%%-idle frame skip\n");
            return 1;
        }
        carafe_pointer_move(200.0, 120.0, NULL);
        carafe_pointer_down(200.0, 120.0, NULL);
        carafe_pointer_up(200.0, 120.0, NULL);
        uint8_t updated = carafe_step_frame(winW, winH, NULL);
        if (!updated || g_op_count <= 0) {
            fprintf(stderr, "tamp --smoke: expected dirty redraw after click\n");
            return 1;
        }
        fprintf(stderr, "tamp --smoke: PASS (Linux Cairo/Pango ABI + 0%%-idle + click redraw, ops=%d)\n", g_op_count);
        return 0;
    }

    if (shotPath) {
        int pw = (int)(winW * 2.0), ph = (int)(winH * 2.0);
        cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
        cairo_t *cr = cairo_create(surf);
        cairo_scale(cr, 2.0, 2.0);
        render_frame_cairo(cr, winW, winH);
        cairo_status_t st = cairo_surface_write_to_png(surf, shotPath);
        cairo_destroy(cr);
        cairo_surface_destroy(surf);
        if (st != CAIRO_STATUS_SUCCESS) {
            fprintf(stderr, "tamp: failed to write PNG %s\n", shotPath);
            return 1;
        }
        fprintf(stderr, "tamp: wrote Linux Cairo screenshot to %s (%.0fx%.0f @2x, ops=%d)\n", shotPath, winW, winH, g_op_count);
        return 0;
    }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "tamp: cannot open X11 display (set DISPLAY or use --smoke / --shot)\n");
        return 1;
    }
    int screen = DefaultScreen(dpy);
    Window win = XCreateSimpleWindow(
        dpy, RootWindow(dpy, screen), 80, 80, (unsigned)winW, (unsigned)winH, 0, 0, 0
    );
    XStoreName(dpy, win, "tamp");
    XSelectInput(dpy, win, ExposureMask | StructureNotifyMask | KeyPressMask |
                           ButtonPressMask | ButtonReleaseMask | PointerMotionMask | FocusChangeMask);
    Atom wmDelete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wmDelete, 1);
    XMapWindow(dpy, win);

    cairo_surface_t *xsurf = cairo_xlib_surface_create(dpy, win, DefaultVisual(dpy, screen), (int)winW, (int)winH);
    cairo_t *cr = cairo_create(xsurf);

    int dragging = 0;
    int running = 1;
    while (running) {
        if (g_redraw_needed) {
            carafe_step_frame(winW, winH, NULL);
            render_frame_cairo(cr, winW, winH);
            cairo_surface_flush(xsurf);
            XFlush(dpy);
            g_redraw_needed = 0;
        }
        XEvent ev;
        XNextEvent(dpy, &ev);
        switch (ev.type) {
            case ClientMessage:
                if ((Atom)ev.xclient.data.l[0] == wmDelete) running = 0;
                break;
            case Expose:
                g_redraw_needed = 1;
                break;
            case ConfigureNotify:
                if ((double)ev.xconfigure.width != winW || (double)ev.xconfigure.height != winH) {
                    winW = (double)ev.xconfigure.width;
                    winH = (double)ev.xconfigure.height;
                    cairo_xlib_surface_set_size(xsurf, (int)winW, (int)winH);
                    g_redraw_needed = 1;
                }
                break;
            case ButtonPress: {
                int32_t mods = ((ev.xbutton.state & Mod1Mask) ? 1 : 0)
                             | ((ev.xbutton.state & ControlMask) ? 2 : 0)
                             | ((ev.xbutton.state & Mod4Mask) ? 4 : 0)
                             | ((ev.xbutton.state & ShiftMask) ? 8 : 0);
                tamp_linux_set_modifiers(mods);
                if (ev.xbutton.button == 1) {
                    dragging = 1;
                    carafe_pointer_down((double)ev.xbutton.x, (double)ev.xbutton.y, NULL);
                    g_redraw_needed = 1;
                } else if (ev.xbutton.button == 4) {
                    carafe_scroll_wheel((double)ev.xbutton.x, (double)ev.xbutton.y, 0.0, -48.0, NULL);
                    g_redraw_needed = 1;
                } else if (ev.xbutton.button == 5) {
                    carafe_scroll_wheel((double)ev.xbutton.x, (double)ev.xbutton.y, 0.0, 48.0, NULL);
                    g_redraw_needed = 1;
                }
                break;
            }
            case ButtonRelease:
                if (ev.xbutton.button == 1) {
                    dragging = 0;
                    carafe_pointer_up((double)ev.xbutton.x, (double)ev.xbutton.y, NULL);
                    g_redraw_needed = 1;
                }
                break;
            case MotionNotify:
                if (dragging) carafe_pointer_drag((double)ev.xmotion.x, (double)ev.xmotion.y, NULL);
                else carafe_pointer_move((double)ev.xmotion.x, (double)ev.xmotion.y, NULL);
                g_redraw_needed = 1;
                break;
            case KeyPress: {
                int32_t mods = ((ev.xkey.state & Mod1Mask) ? 1 : 0)
                             | ((ev.xkey.state & ControlMask) ? 2 : 0)
                             | ((ev.xkey.state & Mod4Mask) ? 4 : 0)
                             | ((ev.xkey.state & ShiftMask) ? 8 : 0);
                tamp_linux_set_modifiers(mods);
                char buf[32];
                KeySym ks = NoSymbol;
                int len = XLookupString(&ev.xkey, buf, sizeof(buf) - 1, &ks, NULL);
                buf[len] = '\0';
                uint8_t shift = (ev.xkey.state & ShiftMask) ? 1 : 0;
                uint8_t cmd = ((ev.xkey.state & ControlMask) || (ev.xkey.state & Mod4Mask)) ? 1 : 0;
                const char *special = map_keysym(ks);
                if (special) {
                    carafe_key_down(special, shift, cmd, NULL);
                } else if (cmd) {
                    const char *kname = XKeysymToString(ks);
                    if (kname) carafe_key_down(kname, shift, cmd, NULL);
                } else if (len > 0 && (unsigned char)buf[0] >= 0x20) {
                    carafe_text_input(buf, NULL);
                }
                g_redraw_needed = 1;
                break;
            }
            case FocusOut:
                carafe_blur(NULL);
                g_redraw_needed = 1;
                break;
        }
    }

    cairo_destroy(cr);
    cairo_surface_destroy(xsurf);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    return 0;
}
