/* template_viewer.c — template preview window.
 * Builds one UIM template page, binds the runtime theme + UIPageView, renders
 * real GL frames through zcsr_runtime_shell, optionally dispatches one host
 * click, and dumps a 24-bit BMP then exits after --frames frames. */
#include "uim_component_manager.h"
#include "uim_templates.h"
#include "uim_widget_host.h"
#include "uim_page_view.h"
#include "uim_page_render.h"
#include "uim_input_scale.h"
#include "zcsr_runtime_config.h"
#include "zcsr_runtime_shell.h"
#include "zcsr/gl_render.h"
#include "zcsr/clock.h"
#include "zcsr/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Viewer {
    const char *tpl, *page_key, *dump, *theme_name;
    int frames, click_x, click_y;
    bool has_click;
    UIM_ComponentManager *m;
    UIM_ComponentManagerConfig cfg;
    uim_PageId entry, page;
    uim_Theme theme;
    UIPageView *view;
    int count;
} Viewer;

static Viewer g_v;

static bool write_bmp24(const char *path, const unsigned char *rgba, int w, int h) {
    FILE *f;
    int stride = (w * 3 + 3) & ~3;
    unsigned char hdr[54];
    unsigned char *row;
    int y, x;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    {
        unsigned int size = 54u + (unsigned int)stride * (unsigned int)h;
        unsigned int hdr_size = 54u, dib = 40u, img = (unsigned int)stride * (unsigned int)h;
        memcpy(hdr + 2, &size, 4);
        memcpy(hdr + 10, &hdr_size, 4);
        memcpy(hdr + 14, &dib, 4);
        memcpy(hdr + 18, &w, 4);
        memcpy(hdr + 22, &h, 4);
        hdr[26] = 1; hdr[28] = 24;
        memcpy(hdr + 34, &img, 4);
    }
    f = fopen(path, "wb");
    if (!f) return false;
    row = (unsigned char *)calloc(1u, (size_t)stride);
    if (!row) { fclose(f); return false; }
    fwrite(hdr, 1u, 54u, f);
    for (y = 0; y < h; ++y) {
        const unsigned char *src = rgba + (size_t)y * (size_t)w * 4u;
        for (x = 0; x < w; ++x) {
            row[x * 3 + 0] = src[x * 4 + 2];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 0];
        }
        fwrite(row, 1u, (size_t)stride, f);
    }
    free(row);
    fclose(f);
    return true;
}

static bool viewer_init(zcsr_gl_renderer *r, int cw, int ch, void *user) {
    Viewer *v = (Viewer *)user;
    float dpi = 1.0f;
    (void)r; (void)cw; (void)ch;
    memset(&v->cfg, 0, sizeof(v->cfg));
    v->cfg.initial_node_capacity = 1024u;
    v->cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&v->cfg, &v->m) != uim_OK) return false;
    dpi = zcsr_runtime_shell_dpi_scale();
    if (dpi <= 0.0f) dpi = 1.0f;
    (void)zcsr_runtime_config_init_theme(&v->theme,
            strcmp(v->theme_name, "light") == 0 ? uim_THEME_LIGHT : uim_THEME_DARK,
            dpi, 16.0f, ".", NULL, NULL);
    {
        uim_Result rc;
        if (strcmp(v->tpl, "combat") == 0)
            rc = uim_template_build_combat(v->m, uim_TEMPLATE_LANG_EN, v->theme.mode, &v->entry);
        else if (strcmp(v->tpl, "anime") == 0)
            rc = uim_template_build_anime(v->m, uim_TEMPLATE_LANG_EN, v->theme.mode, &v->entry);
        else if (strcmp(v->tpl, "card") == 0)
            rc = uim_template_build_card(v->m, uim_TEMPLATE_LANG_EN, v->theme.mode, &v->entry);
        else
            rc = uim_template_build_tower_defense(v->m, uim_TEMPLATE_LANG_EN, v->theme.mode, &v->entry);
        if (rc != uim_OK) return false;
    }
    v->page = v->entry;
    if (v->page_key && v->page_key[0]) {
        uim_PageId found = uim_PAGE_INVALID;
        if (uim_page_find(v->m, v->page_key, &found) == uim_OK) v->page = found;
    }
    v->view = uipage_view_create();
    if (!v->view) return false;
    (void)uipage_view_set_dpi_scale(v->view, dpi);
    (void)uipage_view_set_theme(v->view, &v->theme);
    return true;
}

static void viewer_frame(zcsr_gl_renderer *r, int cw, int ch, void *user) {
    Viewer *v = (Viewer *)user;
    v->count++;
    if (v->count == 1 && v->has_click) {
        uim_WidgetHost host;
        if (uim_widget_host_init(&host, v->m, v->page) == uim_OK) {
            char key[96];
            if (uim_widget_host_click(&host, (float)v->click_x, (float)v->click_y,
                                      key, sizeof(key)) == uim_OK)
                printf("viewer: click %d,%d -> %s\n", v->click_x, v->click_y, key);
            uim_widget_host_shutdown(&host);
        }
    }
    zcsr_gl_clear(r, 0.0f, 0.0f, 0.0f, 1.0f);
    (void)zcsr_page_render(v->view, r, v->m, v->page, 0, 0, cw, ch, NULL);
    if (v->count >= v->frames) {
        if (v->dump && v->dump[0]) {
            size_t bytes = (size_t)cw * (size_t)ch * 4u;
            unsigned char *pix = (unsigned char *)malloc(bytes);
            if (pix && zcsr_gl_read_rgba(r, pix, bytes, NULL, NULL)) {
                (void)write_bmp24(v->dump, pix, cw, ch);
                printf("viewer: wrote %s (%dx%d)\n", v->dump, cw, ch);
            }
            free(pix);
        }
        exit(0);
    }
}

int main(int argc, char **argv) {
    zcsr_runtime_shell_module mod;
    int i;
    g_v.frames = 30;
    g_v.tpl = "combat";
    g_v.theme_name = "dark";
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--template") == 0 && i + 1 < argc) g_v.tpl = argv[++i];
        else if (strcmp(argv[i], "--page") == 0 && i + 1 < argc) g_v.page_key = argv[++i];
        else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc) g_v.theme_name = argv[++i];
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) g_v.frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc) g_v.dump = argv[++i];
        else if (strcmp(argv[i], "--click") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d,%d", &g_v.click_x, &g_v.click_y) == 2) g_v.has_click = true;
        }
    }
    if (!g_v.tpl || !g_v.tpl[0] || g_v.frames < 1) {
        fprintf(stderr, "usage: zcsr_runtime_template_viewer --template combat|anime|card|tower_defense [--page k] [--theme dark|light] [--frames N] [--dump out.bmp] [--click x,y]\n");
        return 1;
    }
    memset(&mod, 0, sizeof(mod));
    mod.title = "ZCSR Template Viewer";
    mod.user = &g_v;
    mod.init = viewer_init;
    mod.frame = viewer_frame;
    return zcsr_window_game_run(&mod, 1, argc, argv);
}
