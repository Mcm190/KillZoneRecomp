/* SPDX-License-Identifier: GPL-2.0-or-later
 * OWL in the game's own Options menu (on by default; owl_menu=0 in settings.ini or
 * GOW3_OWL_MENU=0 turns it off: the launcher's toggle).
 *
 * Killzone Shadow Fall builds its menus at run time from loose text files, interface/menu/view/
 * *.gum: an XML layout (tabbox, tabheader, tabpane, list, listitem, selectview...) with Lua
 * scripts (gMenu:DoAction("open(file:///campaign/newspaper.gum)") opens another page). The game
 * reads them through the guest file layer (runtime_file.c), so OWL can hand it a patched copy:
 *
 *   view/campaign/options.gum   the pause menu's Options (Game / Collectibles / Controller /
 *                               Audio / Display): an OWL tab is added at the end
 *   view/settings/mainsettings.gum  the main menu's Settings: the same OWL tab
 *
 * The copy is made from the player's own file each launch (nothing of the game ships: only this
 * recipe), written to <data>/out/owl-ui/ and served in place of the original. Each insertion
 * needs its anchor exactly once; if one is missing (another game version, a mod) the original is
 * served unchanged and the log says why. The OWL tab's two items open a page under view/owl/,
 * which does not exist: this file serves a small native page there (the game's blurred
 * background, Back closes it) and tells the overlay to draw the OWL page over it
 * (gow3gpu_owl_page_open). When the player leaves the OWL page, runtime_pad.c taps Circle once so
 * the game's page goes back to Options (gow3gpu_owl_back_tap). */
#define _GNU_SOURCE
#include "runtime.h"
#include "../gpu/gow3gpu.h"
#include <ctype.h>
#include <stdarg.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "runtime_owl_menu.h"

/* ---- The recipe (pure text, unit-tested in tests/test_owl_menu.c) ---- */

static const char owl_tab_fmt[] = "\t\t\t\t<tab id=\"tab_owl\" label=\"%s\"/>%s";

/* One list item in the game's own settings style (as controllersettings.gum / options.gum). */
static void owl_item(char **out, size_t *len, size_t *cap, const char *id, const char *action,
                     const char *caption, const char *description, const char *nl);

static int append(char **out, size_t *len, size_t *cap, const char *text, size_t n) {
    if (*len + n + 1 > *cap) {
        size_t c = *cap ? *cap : 4096;
        while (*len + n + 1 > c) c *= 2;
        char *grown = realloc(*out, c);
        if (!grown) return -1;
        *out = grown; *cap = c;
    }
    memcpy(*out + *len, text, n);
    *len += n;
    (*out)[*len] = 0;
    return 0;
}
static int appends(char **out, size_t *len, size_t *cap, const char *text) {
    return append(out, len, cap, text, strlen(text));
}
static int appendf(char **out, size_t *len, size_t *cap, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static int appendf(char **out, size_t *len, size_t *cap, const char *fmt, ...) {
    char buffer[2048];
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(buffer)) return -1;
    return append(out, len, cap, buffer, (size_t)n);
}

static void owl_item(char **out, size_t *len, size_t *cap, const char *id, const char *action,
                     const char *caption, const char *description, const char *nl) {
    appendf(out, len, cap,
        "\t\t\t\t\t<listitem id=\"%s\" class=\"settings\" width=\"1080\" height=\"80\" onaccept=\"%s\" no_cursor_support=\"true\">%s"
        "\t\t\t\t\t\t<panel class=\"box_bg\" height=\"70\"/>%s"
        "\t\t\t\t\t\t<panel width=\"510\" height=\"70\">%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_top\"/>%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_bottom_line\"/>%s"
        "\t\t\t\t\t\t\t<panel class=\"button_settings\" width=\"440\" height=\"50\" valign=\"middle\">%s"
        "\t\t\t\t\t\t\t\t<text class=\"button_caption_large\" valign=\"middle\" x=\"20\">%s</text>%s"
        "\t\t\t\t\t\t\t</panel>%s"
        "\t\t\t\t\t\t</panel>%s"
        "\t\t\t\t\t\t<panel x=\"520\" width=\"560\" height=\"70\">%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_top\"/>%s"
        "\t\t\t\t\t\t\t<panel class=\"h_anchors_bottom_line\"/>%s"
        "\t\t\t\t\t\t\t<text x=\"10\" class=\"title_h_anchors\" valign=\"middle\">%s</text>%s"
        "\t\t\t\t\t\t</panel>%s"
        "\t\t\t\t\t\t<panel class=\"h_anchors_bottom\" width=\"1080\"/>%s"
        "\t\t\t\t\t</listitem>%s",
        id, action, nl, nl, nl, nl, nl, nl, caption, nl, nl, nl, nl, nl, nl, description, nl, nl, nl, nl);
}

static int count_of(const char *text, const char *needle) {
    int n = 0;
    for (const char *p = text; (p = strstr(p, needle)); p += strlen(needle)) ++n;
    return n;
}

/* The OWL tab's list: one item per OWL page, grouped as the launcher groups its settings (the
 * overlay draws page n for the file owl/p<n>_<count>.gum, gow3_overlay.cpp OwlPageId; the last
 * item is Check my setup, owl/setup_<count>.gum). English and Spanish (GOW3_LANGUAGE 3 / 20); plain
 * text: the game's localisation tables have no OWL keys. */
typedef struct { const char *label, *desc; } OwlItemText;
#define OWL_PAGES 8
static const OwlItemText owl_items[2][OWL_PAGES + 1] = {
    {{"Display", "Screen mode, window, resolution, field of view, frame rate, HDR"},
     {"Graphics", "Preset, video memory, textures, detail, sharpening, effects"},
     {"Upscaling and frame generation", "FSR / DLSS / XeSS, upscaling quality, frame generation, Reflex"},
     {"Performance", "Shaders, GPU waits, frames queued, the performance overlay"},
     {"Keyboard and mouse", "Mouse aiming, sensitivity, aim assist, icons; photo mode (F8), free camera (F9/F10)"},
     {"Controller and DualSense", "Sticks, aiming, vibration, light strip, adaptive triggers"},
     {"Interface and sound", "Quick menu, trophies, camera, language, music, sound output"},
     {"Cheats", "God mode, ammo, reload, sprint, Tactical Echo, chapters"},
     {"Check my setup", "What OWL is using on this PC (read only)"}},
    {{"Pantalla", "Modo de pantalla, ventana, resoluci\xc3\xb3n, campo de visi\xc3\xb3n, FPS, HDR"},
     {"Gr\xc3\xa1""ficos", "Ajuste, memoria de video, texturas, detalle, nitidez, efectos"},
     {"Escalado y generaci\xc3\xb3n de fotogramas", "FSR / DLSS / XeSS, calidad, generaci\xc3\xb3n de fotogramas, Reflex"},
     {"Rendimiento", "Shaders, esperas de la GPU, frames en cola, overlay de rendimiento"},
     {"Teclado y mouse", "Apuntar con el mouse, sensibilidad, ayuda de apuntado, iconos; modo foto (F8), c\xc3\xa1mara libre (F9/F10)"},
     {"Mando y DualSense", "Sticks, apuntado, vibraci\xc3\xb3n, barra de luz, gatillos adaptativos"},
     {"Interfaz y sonido", "Men\xc3\xba r\xc3\xa1pido, trofeos, c\xc3\xa1mara, idioma, m\xc3\xbasica, salida de sonido"},
     {"Trucos", "Modo dios, munici\xc3\xb3n, recarga, sprint, Eco t\xc3\xa1""ctico, cap\xc3\xadtulos"},
     {"Revisar mi equipo", "Lo que OWL usa en este PC (solo lectura)"}},
};

int owl_menu_spanish(void) {
    const char *v = getenv("GOW3_LANGUAGE");
    const int id = v ? atoi(v) : 1;
    return id == 3 || id == 20;
}

char *owl_menu_patch(const char *original, const char **problem) {
    static const char tabheader_end[] = "</tabheader>", tabbox_end[] = "</tabbox>", gum_end[] = "</gum>";
    *problem = NULL;
    if (count_of(original, tabheader_end) != 1) { *problem = "no single </tabheader>"; return NULL; }
    if (count_of(original, tabbox_end) != 1) { *problem = "no single </tabbox>"; return NULL; }
    if (count_of(original, gum_end) != 1) { *problem = "no single </gum>"; return NULL; }
    if (strstr(original, "tab_owl")) { *problem = "already has an OWL tab"; return NULL; }
    const char *nl = strstr(original, "\r\n") ? "\r\n" : "\n";
    const OwlItemText *items = owl_items[owl_menu_spanish()];
    char *out = NULL;
    size_t len = 0, cap = 0;
    const char *header = strstr(original, tabheader_end);
    /* The tab goes on its own line before </tabheader>; the text before it ends with the indent
     * of </tabheader>, which stays in front of it. */
    const char *line_start = header;
    while (line_start > original && (line_start[-1] == '\t' || line_start[-1] == ' ')) --line_start;
    append(&out, &len, &cap, original, (size_t)(line_start - original));
    appendf(&out, &len, &cap, owl_tab_fmt, "OWL", nl);
    const char *box = strstr(header, tabbox_end);
    if (!box) { free(out); *problem = "</tabbox> before </tabheader>"; return NULL; }
    const char *box_line = box;
    while (box_line > header && (box_line[-1] == '\t' || box_line[-1] == ' ')) --box_line;
    append(&out, &len, &cap, line_start, (size_t)(box_line - line_start));
    appendf(&out, &len, &cap, "\t\t\t<!-- OWL (PC port): added at run time, the game's file is unchanged -->%s", nl);
    appendf(&out, &len, &cap,
            "\t\t\t<tabpane id=\"tbp_owl\" y=\"100\" class=\"noclip\" default-focus=\"lst_owl\" no_cursor_support=\"true\">%s"
            "\t\t\t\t<list id=\"lst_owl\" class=\"transparent\" width=\"1100\" height=\"800\" y=\"10\" no_cursor_support=\"true\" labelaccept=\"@key{menu_legend_select}\">%s",
            nl, nl);
    for (int i = 0; i <= OWL_PAGES; ++i) {
        char id[32], action[64];
        if (i < OWL_PAGES) {
            snprintf(id, sizeof(id), "lsi_owl_p%d", i);
            snprintf(action, sizeof(action), "script(owlmenuscript,OpenOwlP%d)", i);
        } else {
            snprintf(id, sizeof(id), "lsi_owl_setup");
            snprintf(action, sizeof(action), "script(owlmenuscript,OpenOwlSetup)");
        }
        owl_item(&out, &len, &cap, id, action, items[i].label, items[i].desc, nl);
    }
    appendf(&out, &len, &cap, "\t\t\t\t</list>%s\t\t\t</tabpane>%s", nl, nl);
    const char *end = strstr(box, gum_end);
    if (!end) { free(out); *problem = "</gum> before </tabbox>"; return NULL; }
    append(&out, &len, &cap, box_line, (size_t)(end - box_line));
    /* Each page gets a new name: the game may keep a page it loaded once, and OWL only learns of
     * a page by its file being read. The count lives in the menu's script variables (kept across
     * pages, gMenu:SetScriptVariable as the game's own scripts use it), a local count otherwise. */
    appendf(&out, &len, &cap,
            "\t<script id=\"owlmenuscript\">%s<![CDATA[%s"
            "\t\tlocal owlLocalCount = 0%s"
            "\t\tfunction OwlNextName(inKind)%s"
            "\t\t\towlLocalCount = owlLocalCount + 1%s"
            "\t\t\tlocal n = owlLocalCount%s"
            "\t\t\tlocal ok, v = pcall(function() return gMenu:GetScriptVariable(\"owl_page_count\") end)%s"
            "\t\t\tif ok and v ~= nil and tonumber(v) ~= nil then n = tonumber(v) + 1 end%s"
            "\t\t\tpcall(function() gMenu:SetScriptVariable(\"owl_page_count\", tostring(n)) end)%s"
            "\t\t\tpcall(function() gMenu:PlaySound(\"mnu_sel_gen\", true) end)%s"
            "\t\t\treturn \"file:///owl/\"..inKind..\"_\"..n..\".gum\"%s"
            "\t\tend%s",
            nl, nl, nl, nl, nl, nl, nl, nl, nl, nl, nl, nl);
    for (int i = 0; i <= OWL_PAGES; ++i) {
        char kind[16];
        if (i < OWL_PAGES) snprintf(kind, sizeof(kind), "p%d", i);
        else snprintf(kind, sizeof(kind), "setup");
        appendf(&out, &len, &cap,
                "\t\tfunction OpenOwl%s%s(inEvent)%s"
                "\t\t\tgMenu:DoAction(\"open(\"..OwlNextName(\"%s\")..\")\")%s"
                "\t\tend%s",
                i < OWL_PAGES ? "P" : "Setup", i < OWL_PAGES ? kind + 1 : "", nl, kind, nl, nl);
    }
    appendf(&out, &len, &cap, "]]>%s\t</script>%s", nl, nl);
    appends(&out, &len, &cap, end);
    return out;
}

/* The native page under view/owl/: the game's blurred background and its Back legend; the
 * overlay draws the OWL page over it. */
const char *owl_menu_page(void) {
    return "<gum default-focus=\"pnl_owl\" effect=\"MenuBlurEffect\">\r\n"
           "\t<texture class=\"background\"/>\r\n"
           "\t<!-- OWL (PC port): the OWL page is drawn over this one by the port -->\r\n"
           "\t<panel id=\"pnl_owl\" class=\"projected3d\" x=\"0\" y=\"0\" width=\"1920\" height=\"1080\"\r\n"
           "\t\toncancel=\"back()\" labelcancel=\"@key{menu_legend_back}\">\r\n"
           "\t</panel>\r\n"
           "</gum>\r\n";
}

/* ---- The file layer side ---- */

typedef struct { const char *suffix; int done; int ok; char host[1024]; } OwlPatched;
static OwlPatched owl_files[] = {
    {"interface/menu/view/campaign/options.gum", 0, 0, ""},
    {"interface/menu/view/settings/mainsettings.gum", 0, 0, ""},
};
static pthread_mutex_t owl_lock = PTHREAD_MUTEX_INITIALIZER;
static char owl_page_host[1024];
static int owl_page_ready;

static int owl_enabled(void) {
    static int enabled = -1;
    if (enabled < 0) {
        enabled = gow3gpu_owl_menu_enabled() ? 1 : 0;
        printf("OWL menu: %s (owl_menu in settings.ini / GOW3_OWL_MENU)\n",
               enabled ? "on: OWL tab in the game's Options" : "off");
        fflush(stdout);
    }
    return enabled;
}

static int gum_trace(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("GOW3_GUM_TRACE"); v = e && e[0] == '1'; }
    return v;
}

/* The guest path from "interface/menu/view/" on, lower case, or NULL. */
static const char *view_path(const char *guest, char *lower, size_t size) {
    size_t n = strlen(guest);
    if (n >= size) return NULL;
    for (size_t i = 0; i <= n; ++i) lower[i] = (char)(guest[i] == '\\' ? '/' : tolower((unsigned char)guest[i]));
    return strstr(lower, "interface/menu/view/");
}

static void make_dirs(const char *path) {
    char buffer[1024];
    snprintf(buffer, sizeof(buffer), "%s", path);
    for (char *p = buffer + 1; *p; ++p) {
        if (*p != '/' && *p != '\\') continue;
        const char c = *p;
        *p = 0;
#ifdef _WIN32
        _mkdir(buffer);
#else
        mkdir(buffer, 0755);
#endif
        *p = c;
    }
}

static void owl_dir(char *out, size_t size) {
    const char *data = getenv("GOW3_DATA_DIR");
    if (data && *data) snprintf(out, size, "%s/out/owl-ui", data);
    else snprintf(out, size, "%s/owl-ui", runtime_file_user_dir());
}

static int write_file(const char *path, const char *text) {
    make_dirs(path);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    const size_t n = strlen(text);
    const int ok = fwrite(text, 1, n, f) == n;
    return fclose(f) == 0 && ok ? 0 : -1;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 4 * 1024 * 1024) { fclose(f); return NULL; }
    char *text = malloc((size_t)n + 1);
    if (text && fread(text, 1, (size_t)n, f) != (size_t)n) { free(text); text = NULL; }
    fclose(f);
    if (text) text[n] = 0;
    return text;
}

/* ---- Botzone autostart (test runs only: GOW3_BOTZONE_AUTO) ----
 *
 * Shader recording needs Offline Botzone maps without anyone at the controller. When
 * GOW3_BOTZONE_AUTO=<tiles> is set (comma list of map tile numbers in the Botzone map grid, 1 =
 * top left, as the game lists them; at most 16), five menu pages are served with a timer that
 * presses their own button:
 *   mainmenu*.gum (3 pages)  after 20 s: open warzone/botzone.gum, as the Multiplayer tab's
 *                            Botzone button does (once per map in the list)
 *   warzone/botzone.gum      after 4 s: only the next tile of the list on, GOW3_BOTZONE_BOTS bots
 *                            (1-11, default 11), then the page's own Create() (RunOffline)
 *   warzone/spawnselect.gum  after 3 s: the page's own SetReadyToSpawn(); after 6 s, when still
 *                            not ready, AcceptLoadout() (the disabled-loadout dialog)
 * GOW3_BOTZONE_MODES=<names> (optional): only those mission types on in the playlist, by the page's
 * own gPlaylist:ToggleMission (the names of the page's playlist_missions: body_count, search_and_retrieve,
 * search_and_destroy, capture_and_hold, capture_and_connect, capture_and_secure,
 * infiltrate_and_retrieve, search_and_safeguard); unset, the page's own choice stays.
 * Unset (every player): nothing changes. Each insertion needs its anchors exactly once; if one is
 * missing the page is served as the game has it and the log says why. */
enum { BZ_MENU, BZ_BOTZONE, BZ_SPAWN };
#define BZ_MAX_TILES 16

typedef struct { int count, tiles[BZ_MAX_TILES], bots; unsigned modes; } BotzoneAuto;

/* The mission types of warzone/botzone.gum's playlist_missions, in the page's order. */
static const char *const bz_mode_names[] = {"body_count", "search_and_retrieve", "search_and_destroy",
                                            "capture_and_hold", "capture_and_connect", "capture_and_secure",
                                            "infiltrate_and_retrieve", "search_and_safeguard"};
#define BZ_MODE_COUNT ((int)(sizeof(bz_mode_names) / sizeof(*bz_mode_names)))

/* "capture_and_hold,body_count" -> bit mask in bz_mode_names order; NULL or "" -> 0 (the page's own
 * choice); 1 on success, 0 for an unknown name or an empty item. */
static int botzone_modes_parse(const char *modes, unsigned *out) {
    *out = 0;
    if (!modes || !*modes) return 1;
    for (const char *p = modes; *p;) {
        const char *e = strchr(p, ',');
        const size_t n = e ? (size_t)(e - p) : strlen(p);
        int found = -1;
        for (int i = 0; i < BZ_MODE_COUNT; ++i)
            if (strlen(bz_mode_names[i]) == n && !strncmp(p, bz_mode_names[i], n)) found = i;
        if (found < 0) return 0;
        *out |= 1u << found;
        if (!e) break;
        p = e + 1;
        if (!*p) return 0;
    }
    return 1;
}

/* "6" or "1,2,10": 1 on success (count >= 1), 0 for anything else (empty, a 0, more than 16). */
static int botzone_auto_parse(const char *tiles, const char *bots, BotzoneAuto *out) {
    memset(out, 0, sizeof(*out));
    out->bots = 11;
    if (bots && *bots) {
        char *end = NULL;
        const long b = strtol(bots, &end, 10);
        if (*end || b < 1 || b > 11) return 0;
        out->bots = (int)b;
    }
    if (!tiles || !*tiles) return 0;
    for (const char *p = tiles; *p;) {
        if (!isdigit((unsigned char)*p) || out->count == BZ_MAX_TILES) return 0;
        long v = 0;
        while (isdigit((unsigned char)*p) && v < 1000) v = v * 10 + (*p++ - '0');
        if (v < 1 || v > 32) return 0;
        out->tiles[out->count++] = (int)v;
        if (*p == ',') { ++p; if (!*p) return 0; }
        else if (*p) return 0;
    }
    return out->count > 0;
}

/* The page with its timer(s) and functions, or NULL with *problem saying why. Free the result. */
static char *botzone_auto_patch(const char *original, const char *script_id, int kind, const BotzoneAuto *cfg,
                                const char **problem) {
    static const char gum_end[] = "</gum>", cdata_end[] = "]]>";
    char script_open[96];
    snprintf(script_open, sizeof(script_open), "<script id=\"%s\">", script_id);
    *problem = NULL;
    if (count_of(original, gum_end) != 1) { *problem = "no single </gum>"; return NULL; }
    if (count_of(original, script_open) != 1) { *problem = "no single page script"; return NULL; }
    if (strstr(original, "OwlBotzone")) { *problem = "already has the Botzone autostart"; return NULL; }
    if (kind == BZ_BOTZONE && count_of(original, "function Create()") != 1) { *problem = "no single Create()"; return NULL; }
    if (kind == BZ_SPAWN && (count_of(original, "function SetReadyToSpawn(") != 1 ||
                             count_of(original, "function AcceptLoadout(") != 1)) {
        *problem = "no single SetReadyToSpawn / AcceptLoadout"; return NULL;
    }
    const char *script = strstr(original, script_open);
    const char *cdata = strstr(script, cdata_end);
    const char *end = strstr(original, gum_end);
    if (!cdata || cdata > end) { *problem = "page script has no ]]>"; return NULL; }
    const char *nl = strstr(original, "\r\n") ? "\r\n" : "\n";
    char *out = NULL;
    size_t len = 0, cap = 0;
    /* The functions go into the page's own script (its Lua sees Create(), SetReadyToSpawn()),
     * on their own lines before its ]]>. */
    const char *cdata_line = cdata;
    while (cdata_line > script && (cdata_line[-1] == '\t' || cdata_line[-1] == ' ')) --cdata_line;
    append(&out, &len, &cap, original, (size_t)(cdata_line - original));
    appendf(&out, &len, &cap, "\t-- OWL (PC port, test runs only: GOW3_BOTZONE_AUTO): added at run time%s", nl);
    appendf(&out, &len, &cap,
            "\tfunction OwlBotzoneStep()%s"
            "\t\tlocal ok, v = pcall(function() return gMenu:GetScriptVariable(\"owl_botzone_step\") end)%s"
            "\t\tif ok and v ~= nil and tonumber(v) ~= nil then return tonumber(v) end%s"
            "\t\treturn 0%s"
            "\tend%s",
            nl, nl, nl, nl, nl);
    const char *timers = "";
    char timer_text[512];
    if (kind == BZ_MENU) {
        appendf(&out, &len, &cap,
                "\tfunction OwlBotzoneOpen()%s"
                "\t\tlocal step = OwlBotzoneStep()%s"
                "\t\tif step >= %d then return end%s"
                "\t\tpcall(function() gMenu:SetScriptVariable(\"owl_botzone_step\", tostring(step + 1)) end)%s"
                "\t\tgMenu:DoAction(\"open(file:///warzone/botzone.gum)\")%s"
                "\tend%s",
                nl, nl, cfg->count, nl, nl, nl, nl);
        snprintf(timer_text, sizeof(timer_text),
                 "\t<timer id=\"owl_botzone_timer\" countdown=\"20000\" on-timer-end=\"script(%s,OwlBotzoneOpen)\"/>%s",
                 script_id, nl);
        timers = timer_text;
    } else if (kind == BZ_BOTZONE) {
        appendf(&out, &len, &cap, "\tfunction OwlBotzoneStart()%s\t\tlocal tiles = {", nl);
        for (int i = 0; i < cfg->count; ++i) appendf(&out, &len, &cap, "%s%d", i ? ", " : "", cfg->tiles[i]);
        appendf(&out, &len, &cap,
                "}%s"
                "\t\tlocal want = tiles[OwlBotzoneStep()] or tiles[1]%s"
                "\t\tlocal maps = gRoot:GetTag(\"playlist_maps\")%s"
                "\t\tfor i = 1, 32 do%s"
                "\t\t\tlocal id = maps:GetData(\"level[\"..i..\"]/id/text()\")%s"
                "\t\t\tif id == nil or id == \"\" then break end%s"
                "\t\t\tlocal on = maps:GetData(\"level[\"..i..\"]/enabled/bool()\") == \"true\"%s"
                "\t\t\tif on ~= (i == want) then gPlaylist:ToggleLevel(tonumber(id)) end%s"
                "\t\tend%s"
                "\t\tgPlaylist:GetSettings():SetMaxBotCount(%d)%s",
                nl, nl, nl, nl, nl, nl, nl, nl, nl, cfg->bots, nl);
        if (cfg->modes) {
            /* Wanted missions on first, then the others off, so the playlist never has none. */
            appendf(&out, &len, &cap, "\t\tpcall(function()%s\t\t\tlocal missions = gRoot:GetTag(\"playlist_missions\")%s"
                                      "\t\t\tlocal want = {", nl, nl);
            for (int i = 0, first = 1; i < BZ_MODE_COUNT; ++i)
                if (cfg->modes & (1u << i)) { appendf(&out, &len, &cap, "%s%s = true", first ? "" : ", ", bz_mode_names[i]); first = 0; }
            appendf(&out, &len, &cap, "}%s\t\t\tlocal names = {", nl);
            for (int i = 0; i < BZ_MODE_COUNT; ++i) appendf(&out, &len, &cap, "%s\"%s\"", i ? ", " : "", bz_mode_names[i]);
            appendf(&out, &len, &cap,
                    "}%s"
                    "\t\t\tfor pass = 1, 2 do%s"
                    "\t\t\t\tfor _, name in ipairs(names) do%s"
                    "\t\t\t\t\tlocal kind = missions:GetData(name .. \"/type/text()\")%s"
                    "\t\t\t\t\tlocal state = missions:GetData(name .. \"/enabled/text()\")%s"
                    "\t\t\t\t\tlocal on = state == \"true\" or state == \"1\"%s"
                    "\t\t\t\t\tlocal wanted = want[name] == true%s"
                    "\t\t\t\t\tif kind ~= nil and kind ~= \"\" and on ~= wanted and wanted == (pass == 1) then gPlaylist:ToggleMission(tonumber(kind)) end%s"
                    "\t\t\t\tend%s"
                    "\t\t\tend%s"
                    "\t\tend)%s",
                    nl, nl, nl, nl, nl, nl, nl, nl, nl, nl, nl);
        }
        appendf(&out, &len, &cap, "\t\tCreate()%s\tend%s", nl, nl);
        snprintf(timer_text, sizeof(timer_text),
                 "\t<timer id=\"owl_botzone_timer\" countdown=\"4000\" on-timer-end=\"script(%s,OwlBotzoneStart)\"/>%s",
                 script_id, nl);
        timers = timer_text;
    } else {
        appendf(&out, &len, &cap,
                "\tfunction OwlBotzoneSpawn()%s"
                "\t\tSetReadyToSpawn(nil)%s"
                "\tend%s"
                "\tfunction OwlBotzoneSpawnCheck()%s"
                "\t\tlocal map = gRoot:GetTag(\"slc_spawnmap\")%s"
                "\t\tif map ~= nil and not map:IsReadyToSpawn() and not gGame:IsLocalPlayerSpectating() then AcceptLoadout() end%s"
                "\tend%s",
                nl, nl, nl, nl, nl, nl, nl);
        snprintf(timer_text, sizeof(timer_text),
                 "\t<timer id=\"owl_botzone_timer\" countdown=\"3000\" on-timer-end=\"script(%s,OwlBotzoneSpawn)\"/>%s"
                 "\t<timer id=\"owl_botzone_check\" countdown=\"6000\" on-timer-end=\"script(%s,OwlBotzoneSpawnCheck)\"/>%s",
                 script_id, nl, script_id, nl);
        timers = timer_text;
    }
    /* The timers are children of <gum>, as the game's own (mapvote.gum), on lines before </gum>. */
    const char *end_line = end;
    while (end_line > cdata && (end_line[-1] == '\t' || end_line[-1] == ' ')) --end_line;
    append(&out, &len, &cap, cdata_line, (size_t)(end_line - cdata_line));
    appendf(&out, &len, &cap, "\t<!-- OWL (PC port, test runs only: GOW3_BOTZONE_AUTO): added at run time -->%s", nl);
    appends(&out, &len, &cap, timers);
    appends(&out, &len, &cap, end_line);
    return out;
}

typedef struct { const char *suffix, *script; int kind, done, ok; char host[1024]; } BotzonePatched;
static BotzonePatched bz_files[] = {
    {"interface/menu/view/mainmenu.gum", "mainmenu_script", BZ_MENU, 0, 0, ""},
    {"interface/menu/view/mainmenu_start.gum", "mainmenu_start_script", BZ_MENU, 0, 0, ""},
    {"interface/menu/view/mainmenu_continue.gum", "mainmenu_continue_script", BZ_MENU, 0, 0, ""},
    {"interface/menu/view/warzone/botzone.gum", "addplaylistscript", BZ_BOTZONE, 0, 0, ""},
    {"interface/menu/view/warzone/spawnselect.gum", "spawnselectscript", BZ_SPAWN, 0, 0, ""},
};

static int bz_state = -1; /* read once; tests/test_botzone_auto.c sets it back to -1 */
static BotzoneAuto bz_cfg;
static const BotzoneAuto *botzone_auto(void) {
    int state = bz_state;
    BotzoneAuto cfg = bz_cfg;
    if (state < 0) {
        const char *tiles = getenv("GOW3_BOTZONE_AUTO"), *bots = getenv("GOW3_BOTZONE_BOTS");
        const char *modes = getenv("GOW3_BOTZONE_MODES");
        state = botzone_auto_parse(tiles, bots, &cfg);
        if (state && !botzone_modes_parse(modes, &cfg.modes)) {
            printf("Botzone auto: GOW3_BOTZONE_MODES=%s not understood (names of the page's missions, comma "
                   "separated): the page's own missions\n", modes);
            cfg.modes = 0;
        }
        if (state) {
            printf("Botzone auto: on (GOW3_BOTZONE_AUTO, test runs): tiles");
            for (int i = 0; i < cfg.count; ++i) printf("%s%d", i ? "," : " ", cfg.tiles[i]);
            printf(", %d bots", cfg.bots);
            for (int i = 0, first = 1; i < BZ_MODE_COUNT; ++i)
                if (cfg.modes & (1u << i)) { printf("%s%s", first ? ", missions " : ",", bz_mode_names[i]); first = 0; }
            printf("\n");
        } else if ((tiles && *tiles) || (bots && *bots)) {
            printf("Botzone auto: off: GOW3_BOTZONE_AUTO=%s / GOW3_BOTZONE_BOTS=%s not understood "
                   "(tiles 1-32, comma separated, at most 16; bots 1-11)\n", tiles ? tiles : "", bots ? bots : "");
        }
        fflush(stdout);
        bz_cfg = cfg;
        bz_state = state;
    }
    return bz_state ? &bz_cfg : NULL;
}

/* As runtime_owl_menu_redirect, for the Botzone autostart pages: 1 when `host` now names the copy. */
static int botzone_auto_redirect(const char *view, char *host, size_t size) {
    const BotzoneAuto *cfg = botzone_auto();
    if (!cfg) return 0;
    for (size_t i = 0; i < sizeof(bz_files) / sizeof(*bz_files); ++i) {
        BotzonePatched *f = &bz_files[i];
        if (strcmp(view, f->suffix)) continue;
        struct stat st;
        if (stat(host, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
        pthread_mutex_lock(&owl_lock);
        char *original = f->done ? NULL : read_file(host);
        if (!f->done && original) {
            f->done = 1;
            const char *problem = "cannot read the game's file";
            char *patched = botzone_auto_patch(original, f->script, f->kind, cfg, &problem);
            if (patched) {
                char dir[900];
                owl_dir(dir, sizeof(dir));
                snprintf(f->host, sizeof(f->host), "%s/botzone-auto/%s", dir, f->suffix + strlen("interface/menu/"));
                if (write_file(f->host, patched) == 0) {
                    f->ok = 1;
                    printf("Botzone auto: %s served with its timer (%s)\n", f->suffix, f->host);
                } else {
                    printf("Botzone auto: cannot write %s: stock %s kept\n", f->host, f->suffix);
                }
            } else {
                printf("Botzone auto: %s left as the game has it (%s)\n", f->suffix, problem);
            }
            fflush(stdout);
            free(patched);
            free(original);
        }
        const int ok = f->ok && strlen(f->host) < size;
        if (ok) snprintf(host, size, "%s", f->host);
        pthread_mutex_unlock(&owl_lock);
        return ok;
    }
    return 0;
}

/* runtime_file.c open, test runs only: each multiplayer level the game opens files of, once
 * ("Botzone auto: map levels.multi_player.mp_06"), so tools/botzone_sweep.ps1 learns which map a tile is. */
void runtime_botzone_auto_level(const char *guest) {
    if (!botzone_auto()) return;
    static char seen[32][48];
    static int seen_count;
    const char *p = strstr(guest, "levels.multi_player.");
    if (!p) return;
    p += strlen("levels.multi_player.");
    char name[48];
    size_t n = 0;
    while (n + 1 < sizeof(name) && (isalnum((unsigned char)p[n]) || p[n] == '_')) { name[n] = p[n]; ++n; }
    name[n] = 0;
    if (!n) return;
    pthread_mutex_lock(&owl_lock);
    int fresh = seen_count < 32;
    for (int i = 0; i < seen_count && fresh; ++i) if (!strcmp(seen[i], name)) fresh = 0;
    if (fresh) snprintf(seen[seen_count++], sizeof(seen[0]), "%s", name);
    pthread_mutex_unlock(&owl_lock);
    if (fresh) { printf("Botzone auto: map levels.multi_player.%s\n", name); fflush(stdout); }
}

int runtime_owl_menu_redirect(const char *guest, char *host, size_t size) {
    char lower[1024];
    const char *view = view_path(guest, lower, sizeof(lower));
    if (!view) return 0;
    /* Test runs (GOW3_BOTZONE_AUTO): before the OWL tab, which never patches these pages. */
    if (botzone_auto_redirect(view, host, size)) return 1;
    if (!owl_enabled()) return 0;
    if (!strncmp(view, "interface/menu/view/owl/", 24)) {
        pthread_mutex_lock(&owl_lock);
        if (!owl_page_ready) {
            char dir[900];
            owl_dir(dir, sizeof(dir));
            snprintf(owl_page_host, sizeof(owl_page_host), "%s/view/owl/page.gum", dir);
            owl_page_ready = write_file(owl_page_host, owl_menu_page()) == 0 ? 1 : -1;
            if (owl_page_ready < 0) printf("OWL menu: cannot write %s\n", owl_page_host);
        }
        const int ready = owl_page_ready > 0;
        pthread_mutex_unlock(&owl_lock);
        if (!ready || strlen(owl_page_host) >= size) return 0;
        snprintf(host, size, "%s", owl_page_host);
        return 1;
    }
    for (size_t i = 0; i < sizeof(owl_files) / sizeof(*owl_files); ++i) {
        OwlPatched *f = &owl_files[i];
        if (strcmp(view, f->suffix)) continue;
        /* The game also looks the name up where there is no such file (its patch folder first):
         * leave those lookups alone, and patch from the first copy that exists. */
        struct stat st;
        if (stat(host, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
        pthread_mutex_lock(&owl_lock);
        char *original = f->done ? NULL : read_file(host);
        if (!f->done && original) {
            f->done = 1;
            const char *problem = "cannot read the game's file";
            char *patched = owl_menu_patch(original, &problem);
            if (patched) {
                char dir[900];
                owl_dir(dir, sizeof(dir));
                snprintf(f->host, sizeof(f->host), "%s/%s", dir, f->suffix + strlen("interface/menu/"));
                if (write_file(f->host, patched) == 0) {
                    f->ok = 1;
                    printf("OWL menu: %s served with the OWL tab (%zu -> %zu bytes, %s)\n", f->suffix,
                           strlen(original), strlen(patched), f->host);
                } else {
                    printf("OWL menu: cannot write %s: stock %s kept\n", f->host, f->suffix);
                }
            } else {
                printf("OWL menu: %s left as the game has it (%s)\n", f->suffix, problem);
            }
            fflush(stdout);
            free(patched);
            free(original);
        }
        const int ok = f->ok && strlen(f->host) < size;
        if (ok) snprintf(host, size, "%s", f->host);
        pthread_mutex_unlock(&owl_lock);
        return ok;
    }
    return 0;
}

void runtime_owl_menu_opened(const char *guest) {
    char lower[1024];
    const char *view = view_path(guest, lower, sizeof(lower));
    if (!view) return;
    const int owl = !strncmp(view, "interface/menu/view/owl/", 24);
    if (gum_trace() || (owl_enabled() && owl)) {
        printf("OWL menu: game opened %s\n", view + strlen("interface/menu/view/"));
        fflush(stdout);
    }
    if (!owl || !owl_enabled()) return;
    /* setup_<n>.gum: Check my setup (100); p<k>_<n>.gum: settings page k; settings_<n>.gum (the
     * first prototype's name): page 0. */
    const char *name = view + 24;
    int page = 0;
    if (!strncmp(name, "setup", 5)) page = 100;
    else if (name[0] == 'p' && name[1] >= '0' && name[1] <= '9') page = atoi(name + 1);
    if (page != 100 && (page < 0 || page >= OWL_PAGES)) page = 0;
    gow3gpu_owl_page_open(page);
}
