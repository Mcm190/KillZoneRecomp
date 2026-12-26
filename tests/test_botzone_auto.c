/* SPDX-License-Identifier: GPL-2.0-or-later
 * The Botzone autostart recipe for test runs (GOW3_BOTZONE_AUTO, src/runtime_owl_menu.c) on sample
 * pages and, when GOW3_GAME_DIR (or the default folder) holds the game, on the player's own
 * mainmenu*.gum, warzone/botzone.gum and warzone/spawnselect.gum (read only). With a second
 * argument the served copies are left in that folder for a look.
 * Build: clang -std=c11 -Wall -Wextra -Werror -Isrc tests/test_botzone_auto.c -o out/botzone-auto-test -lpthread */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *runtime_file_user_dir(void) { return "."; }
int gow3gpu_owl_menu_enabled(void) { return 0; } /* the autostart does not depend on the OWL tab */
void gow3gpu_owl_page_open(int page) { (void)page; }
#include "../src/runtime_owl_menu.c"

static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static int count(const char *text, const char *needle) {
    int n = 0;
    for (const char *p = text; (p = strstr(p, needle)); p += strlen(needle)) ++n;
    return n;
}

/* Lua words of the inserted block: every function / if / for opens a block that `end` closes. */
static int word(const char *text, const char *p, const char *w) {
    const size_t n = strlen(w);
    if (strncmp(p, w, n)) return 0;
    const char before = p > text ? p[-1] : ' ', after = p[n];
    const int edge_b = !(before == '_' || (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') || (before >= '0' && before <= '9'));
    const int edge_a = !(after == '_' || (after >= 'a' && after <= 'z') || (after >= 'A' && after <= 'Z') || (after >= '0' && after <= '9'));
    return edge_b && edge_a;
}
static int lua_balanced(const char *block, size_t n) {
    int opens = 0, ends = 0, in_string = 0;
    for (const char *p = block; p < block + n; ++p) {
        if (*p == '"') { in_string = !in_string; continue; }
        if (in_string) continue;
        if (word(block, p, "function") || word(block, p, "if") || word(block, p, "for")) ++opens;
        else if (word(block, p, "end")) ++ends;
    }
    return opens > 0 && opens == ends && !in_string;
}
/* The inserted Lua: from the OWL comment line to the page script's ]]>. */
static void check_lua(const char *patched) {
    const char *start = strstr(patched, "-- OWL (PC port, test runs only");
    CHECK(start != NULL);
    if (!start) return;
    const char *stop = strstr(start, "]]>");
    CHECK(stop != NULL);
    if (stop) CHECK(lua_balanced(start, (size_t)(stop - start)));
}

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *t = malloc((size_t)n + 1);
    if (fread(t, 1, (size_t)n, f) != (size_t)n) n = 0;
    t[n] = 0;
    fclose(f);
    return t;
}

static void check_page(const char *name, const char *original, const char *script, int kind, const BotzoneAuto *cfg,
                       const char *keep_dir) {
    const char *problem = NULL;
    char *patched = botzone_auto_patch(original, script, kind, cfg, &problem);
    CHECK(patched != NULL);
    if (!patched) { printf("  %s: %s\n", name, problem); return; }
    CHECK(count(patched, "</gum>") == 1 && count(patched, "]]>") == count(original, "]]>"));
    CHECK(count(patched, "<timer id=\"owl_botzone_timer\"") == 1);
    /* The timer sits after the page script, before </gum>; the functions inside the script. */
    char open[96];
    snprintf(open, sizeof(open), "<script id=\"%s\">", script);
    const char *s = strstr(patched, open), *fn = strstr(patched, "function OwlBotzoneStep()");
    CHECK(s && fn && fn > s && fn < strstr(s, "]]>"));
    CHECK(strstr(patched, "owl_botzone_timer") > strstr(s, "</script>"));
    CHECK(strstr(patched, "owl_botzone_timer") < strstr(patched, "</gum>"));
    /* The original text is all still there, in order: only insertions. */
    size_t i = 0, j = 0;
    const size_t n = strlen(original), m = strlen(patched);
    while (i < n && j < m) { if (original[i] == patched[j]) ++i; ++j; }
    CHECK(i == n);
    /* The file's own line ends. */
    if (strstr(original, "\r\n")) CHECK(count(patched, "\n") == count(patched, "\r\n"));
    else CHECK(!strstr(patched, "\r"));
    check_lua(patched);
    const char *p2 = NULL;
    CHECK(botzone_auto_patch(patched, script, kind, cfg, &p2) == NULL && p2); /* never twice */
    if (kind == BZ_MENU) {
        CHECK(strstr(patched, "script(") && strstr(patched, ",OwlBotzoneOpen)\"/>"));
        CHECK(strstr(patched, "open(file:///warzone/botzone.gum)") != NULL);
        char limit[32];
        snprintf(limit, sizeof(limit), "if step >= %d then", cfg->count);
        CHECK(strstr(patched, limit) != NULL);
    } else if (kind == BZ_BOTZONE) {
        CHECK(strstr(patched, ",OwlBotzoneStart)\"/>") != NULL);
        CHECK(strstr(patched, "\t\tCreate()") != NULL);
        char bots[64];
        snprintf(bots, sizeof(bots), "SetMaxBotCount(%d)", cfg->bots);
        CHECK(strstr(patched, bots) != NULL);
    } else {
        CHECK(strstr(patched, ",OwlBotzoneSpawn)\"/>") && strstr(patched, ",OwlBotzoneSpawnCheck)\"/>"));
    }
    if (keep_dir) {
        char path[1024];
        const char *base = strrchr(name, '/');
        snprintf(path, sizeof(path), "%s/%s", keep_dir, base ? base + 1 : name);
        CHECK(write_file(path, patched) == 0);
    }
    free(patched);
}

int main(int argc, char **argv) {
    const char *keep = argc > 2 ? argv[2] : NULL;
    BotzoneAuto cfg;
    /* Parsing: tiles 1-32, comma separated, at most 16; bots 1-11, default 11. */
    CHECK(botzone_auto_parse("6", NULL, &cfg) && cfg.count == 1 && cfg.tiles[0] == 6 && cfg.bots == 11);
    CHECK(botzone_auto_parse("1,2,10", "5", &cfg) && cfg.count == 3 && cfg.tiles[2] == 10 && cfg.bots == 5);
    CHECK(botzone_auto_parse("32", "1", &cfg) && cfg.tiles[0] == 32 && cfg.bots == 1);
    CHECK(!botzone_auto_parse(NULL, NULL, &cfg));
    CHECK(!botzone_auto_parse("", NULL, &cfg));
    CHECK(!botzone_auto_parse("0", NULL, &cfg));
    CHECK(!botzone_auto_parse("33", NULL, &cfg));
    CHECK(!botzone_auto_parse("1,", NULL, &cfg));
    CHECK(!botzone_auto_parse(",1", NULL, &cfg));
    CHECK(!botzone_auto_parse("1;2", NULL, &cfg));
    CHECK(!botzone_auto_parse("mp_06", NULL, &cfg));
    CHECK(!botzone_auto_parse("6", "12", &cfg));
    CHECK(!botzone_auto_parse("6", "0", &cfg));
    CHECK(!botzone_auto_parse("6", "x", &cfg));
    CHECK(!botzone_auto_parse("1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17", NULL, &cfg));
    CHECK(botzone_auto_parse("1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16", NULL, &cfg) && cfg.count == 16);

    /* Samples, both line ends. */
    botzone_auto_parse("6,2", "11", &cfg);
    static const char menu_crlf[] =
        "<gum>\r\n\t<panel/>\r\n\t<script id=\"mainmenu_script\">\r\n<![CDATA[\r\n\tfunction OnPageOn()\r\n\tend\r\n]]>\r\n"
        "\t</script>\r\n</gum>\r\n";
    check_page("menu (CRLF)", menu_crlf, "mainmenu_script", BZ_MENU, &cfg, NULL);
    static const char botzone_lf[] =
        "<gum>\n<script id=\"addplaylistscript\">\n<![CDATA[\nfunction Create()\nend\n]]>\n</script>\n</gum>\n";
    check_page("botzone (LF)", botzone_lf, "addplaylistscript", BZ_BOTZONE, &cfg, NULL);
    /* GOW3_BOTZONE_MODES: names of the page's missions; unset or empty = the page's own choice. */
    unsigned modes = 99;
    CHECK(botzone_modes_parse(NULL, &modes) && modes == 0);
    CHECK(botzone_modes_parse("", &modes) && modes == 0);
    CHECK(botzone_modes_parse("body_count", &modes) && modes == 1u);
    CHECK(botzone_modes_parse("capture_and_hold,search_and_safeguard", &modes) && modes == ((1u << 3) | (1u << 7)));
    CHECK(!botzone_modes_parse("deathmatch", &modes));
    CHECK(!botzone_modes_parse("body_count,", &modes));
    CHECK(!botzone_modes_parse(",body_count", &modes));
    CHECK(!botzone_modes_parse("body_count,,capture_and_hold", &modes));
    CHECK(!botzone_modes_parse("body_coun", &modes));
    {
        const char *problem = NULL;
        char *plain = botzone_auto_patch(botzone_lf, "addplaylistscript", BZ_BOTZONE, &cfg, &problem);
        CHECK(plain && !strstr(plain, "ToggleMission") && !strstr(plain, "playlist_missions"));
        free(plain);
        BotzoneAuto with = cfg;
        CHECK(botzone_modes_parse("capture_and_hold,body_count", &with.modes));
        check_page("botzone with missions (LF)", botzone_lf, "addplaylistscript", BZ_BOTZONE, &with, NULL);
        char *patched = botzone_auto_patch(botzone_lf, "addplaylistscript", BZ_BOTZONE, &with, &problem);
        CHECK(patched && strstr(patched, "local want = {body_count = true, capture_and_hold = true}"));
        CHECK(patched && strstr(patched, "gPlaylist:ToggleMission(tonumber(kind))"));
        /* the missions are set before Create(), inside the same function */
        CHECK(patched && strstr(patched, "ToggleMission") < strstr(patched, "\t\tCreate()"));
        CHECK(patched && strstr(patched, "SetMaxBotCount(11)") < strstr(patched, "playlist_missions"));
        free(patched);
    }
    static const char spawn[] =
        "<gum>\n<script id=\"spawnselectscript\">\n<![CDATA[\nfunction SetReadyToSpawn(inEvent)\nend\n"
        "function AcceptLoadout()\nend\n]]>\n</script>\n</gum>\n";
    check_page("spawn (LF)", spawn, "spawnselectscript", BZ_SPAWN, &cfg, NULL);
    /* Anchors missing or repeated: refused, the caller serves the original. */
    const char *problem = NULL;
    CHECK(botzone_auto_patch("<gum><panel/></gum>", "mainmenu_script", BZ_MENU, &cfg, &problem) == NULL && problem);
    CHECK(botzone_auto_patch("<gum></gum><gum></gum>", "x", BZ_MENU, &cfg, &problem) == NULL && problem);
    CHECK(botzone_auto_patch("<gum><script id=\"addplaylistscript\"><![CDATA[ ]]></script></gum>", "addplaylistscript",
                             BZ_BOTZONE, &cfg, &problem) == NULL && problem); /* no Create() */
    CHECK(botzone_auto_patch("<gum><script id=\"spawnselectscript\"><![CDATA[ function SetReadyToSpawn() end ]]></script></gum>",
                             "spawnselectscript", BZ_SPAWN, &cfg, &problem) == NULL && problem); /* no AcceptLoadout */
    CHECK(botzone_auto_patch("<gum><script id=\"s\"></script></gum>", "s", BZ_MENU, &cfg, &problem) == NULL && problem);

    /* Unset: nothing is served (every player). */
    char host[1024] = "x";
    CHECK(botzone_auto_redirect("interface/menu/view/warzone/botzone.gum", host, sizeof(host)) == 0);

    const char *game = getenv("GOW3_GAME_DIR");
    if (!game || !*game) game = "E:/Games/Killzone Shadow Fall";
    int seen = 0;
    for (size_t i = 0; i < sizeof(bz_files) / sizeof(*bz_files); ++i) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", game, bz_files[i].suffix);
        char *text = slurp(path);
        if (!text) { printf("skip %s (no game files)\n", bz_files[i].suffix); continue; }
        ++seen;
        check_page(bz_files[i].suffix, text, bz_files[i].script, bz_files[i].kind, &cfg, keep);
        free(text);
    }
    /* The file layer with the variable set: the five pages are served from owl-ui/botzone-auto,
     * other pages and copies that do not exist are left alone. */
    if (seen) {
#ifdef _WIN32
        _putenv_s("GOW3_BOTZONE_AUTO", "6,2");
#else
        setenv("GOW3_BOTZONE_AUTO", "6,2", 1);
#endif
        bz_state = -1;
        for (size_t i = 0; i < sizeof(bz_files) / sizeof(*bz_files); ++i) {
            char guest[1024], path[1024];
            snprintf(guest, sizeof(guest), "/app0/localcachepink/%s", bz_files[i].suffix);
            snprintf(path, sizeof(path), "%s/no-such-folder/%s", game, bz_files[i].suffix);
            CHECK(runtime_owl_menu_redirect(guest, path, sizeof(path)) == 0);
            snprintf(guest, sizeof(guest), "/app0/%s", bz_files[i].suffix);
            snprintf(path, sizeof(path), "%s/%s", game, bz_files[i].suffix);
            CHECK(runtime_owl_menu_redirect(guest, path, sizeof(path)) == 1);
            CHECK(strstr(path, "botzone-auto") != NULL);
            char *served = slurp(path);
            CHECK(served && strstr(served, "owl_botzone_timer"));
            free(served);
        }
        char other[1024];
        snprintf(other, sizeof(other), "%s/interface/menu/view/warzone/scoreboard.gum", game);
        CHECK(runtime_owl_menu_redirect("/app0/interface/menu/view/warzone/scoreboard.gum", other, sizeof(other)) == 0);
        CHECK(strstr(other, "botzone-auto") == NULL);
        /* The map line: once per level, whatever file of it is opened. */
        runtime_botzone_auto_level("/app0/localcachepink/lumps/levels.multi_player.mp_06.level_bsp.core");
        runtime_botzone_auto_level("/app0/localcachepink/lumps/levels.multi_player.mp_06.shared.core.patch");
        runtime_botzone_auto_level("/app0/localcachepink/lumps/levels.multi_player.mp_dlc02.level_bsp.core");
    }
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("botzone auto test: all passed (%d game pages)\n", seen);
    return 0;
}
