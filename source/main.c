/*
 * LeafVerse 3DS Patcher
 * Copyright (c) 2026 Streetisreal
 * Licensed under the MIT License (see LICENSE).
 *
 * Installs the files that make the 3DS Miiverse app open LeafVerse,
 * or puts Pretendo's Juxt files back.
 */
#include <3ds.h>
#include <citro2d.h>
#include <stdarg.h>
#include <curl/curl.h>
#include <errno.h>
#include <malloc.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define APP_VERSION   "2.0.0"
#define SERVER_URL    "https://leafverse.streetisreal.com"
#define PATCH_URL     SERVER_URL "/patches/3ds/"
#define TOKEN_SECRET  "4PJ6irIjYC4buMyF"
#define LEAF_FOLDER   "sdmc:/leaf"
#define TOKEN_PATH    LEAF_FOLDER "/token.txt"
#define CA_BUNDLE     "romfs:/cacert.pem"

#define SOC_BUFFER_SIZE  0x100000
#define ACT_BUFFER_SIZE  0x20000
#define ACT_SDK_VERSION  0x90C00C8
#define MAX_DOWNLOAD     (512 * 1024)
#define KEY_LENGTH       20
#define TRIES            3

#define LOG_LINES   9
#define LOG_WIDTH   64

enum { LOG_NORMAL, LOG_GOOD, LOG_BAD, LOG_WARN };

static void ui_log(int kind, const char *fmt, ...);

typedef struct {
    const char *name;
    const char *sd_path;
} SdFile;

static const SdFile kSdFiles[] = {
    { "0004013000002902.ips", "sdmc:/luma/sysmodules/0004013000002902.ips" },
    { "0004013000003802.ips", "sdmc:/luma/sysmodules/0004013000003802.ips" },
    { "america.ips",          "sdmc:/luma/titles/000400300000BD02/code.ips" },
    { "europe.ips",           "sdmc:/luma/titles/000400300000BE02/code.ips" },
    { "japan.ips",            "sdmc:/luma/titles/000400300000BC02/code.ips" },
    { "juxt-prod.pem",        "sdmc:/3ds/juxt-prod.pem" },
};
#define SD_FILE_COUNT (sizeof(kSdFiles) / sizeof(kSdFiles[0]))

typedef struct {
    u8 *bytes;
    size_t used;
    size_t size;
} Download;

static u32 *g_soc_buffer = NULL;
static u32 *g_act_buffer = NULL;
static Handle g_act_block = 0;
static bool g_act_ready = false;

static size_t keep_bytes(char *data, size_t item_size, size_t items, void *user)
{
    Download *dl = (Download *)user;
    size_t count = item_size * items;
    if (dl->used + count > dl->size)
        return 0;
    memcpy(dl->bytes + dl->used, data, count);
    dl->used += count;
    return count;
}

static void create_parent_folders(const char *path)
{
    char work[256];
    snprintf(work, sizeof(work), "%s", path);
    char *start = strchr(work, '/');
    if (!start)
        return;
    for (char *c = start + 1; *c; c++) {
        if (*c == '/') {
            *c = '\0';
            mkdir(work, 0777);
            *c = '/';
        }
    }
}

static bool save_bytes(const char *path, const u8 *bytes, size_t count)
{
    char temp_path[260];
    snprintf(temp_path, sizeof(temp_path), "%s.new", path);
    create_parent_folders(path);

    FILE *f = fopen(temp_path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(bytes, 1, count, f) == count;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(temp_path);
        return false;
    }
    remove(path);
    if (rename(temp_path, path) != 0) {
        remove(temp_path);
        return false;
    }
    return true;
}

static bool download_once(const char *url, Download *dl, char *why, size_t why_len)
{
    CURL *curl = curl_easy_init();
    if (!curl) {
        snprintf(why, why_len, "could not start download");
        return false;
    }
    dl->used = 0;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "LeafVerse-3DS-Patcher/" APP_VERSION);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, keep_bytes);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, dl);
    curl_easy_setopt(curl, CURLOPT_CAINFO, CA_BUNDLE);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);

    if (result == CURLE_PEER_FAILED_VERIFICATION || result == CURLE_SSL_CACERT_BADFILE) {
        snprintf(why, why_len, "secure connection failed (is the 3DS date and time right?)");
        return false;
    }
    if (result != CURLE_OK) {
        snprintf(why, why_len, "%s", curl_easy_strerror(result));
        return false;
    }
    if (status != 200) {
        snprintf(why, why_len, "server answered %ld", status);
        return false;
    }
    if (dl->used == 0) {
        snprintf(why, why_len, "file was empty");
        return false;
    }
    return true;
}

static bool install_sd_files(const char *folder)
{
    Download dl = { .bytes = malloc(MAX_DOWNLOAD), .used = 0, .size = MAX_DOWNLOAD };
    if (!dl.bytes) {
        ui_log(LOG_BAD, "Not enough memory.");
        return false;
    }

    bool all_ok = true;
    for (size_t i = 0; i < SD_FILE_COUNT && all_ok; i++) {
        char url[256];
        char why[128] = "";
        snprintf(url, sizeof(url), PATCH_URL "%s%s", folder, kSdFiles[i].name);

        bool got_it = false;
        for (int attempt = 1; attempt <= TRIES && !got_it; attempt++) {
            got_it = download_once(url, &dl, why, sizeof(why));
            if (!got_it && attempt < TRIES)
                svcSleepThread(1000000000LL);
        }
        if (!got_it) {
            ui_log(LOG_BAD, "%s: %s", kSdFiles[i].name, why);
            all_ok = false;
            break;
        }
        if (!save_bytes(kSdFiles[i].sd_path, dl.bytes, dl.used)) {
            ui_log(LOG_BAD, "%s: could not write to the SD card", kSdFiles[i].name);
            all_ok = false;
            break;
        }
        ui_log(LOG_GOOD, "%s  OK", kSdFiles[i].name);
    }
    free(dl.bytes);
    return all_ok;
}

static Result start_account_service(void)
{
    Result res = actInit(true);
    if (R_FAILED(res))
        return res;
    g_act_buffer = memalign(0x1000, ACT_BUFFER_SIZE);
    if (!g_act_buffer)
        return -1;
    res = svcCreateMemoryBlock(&g_act_block, (u32)g_act_buffer, ACT_BUFFER_SIZE, 0, MEMPERM_READWRITE);
    if (R_FAILED(res))
        return res;
    res = ACT_Initialize(ACT_SDK_VERSION, ACT_BUFFER_SIZE, g_act_block);
    if (R_SUCCEEDED(res))
        g_act_ready = true;
    return res;
}

static void stop_account_service(void)
{
    if (g_act_block)
        svcCloseHandle(g_act_block);
    actExit();
    free(g_act_buffer);
}

static void random_key(char *out)
{
    static const char letters[] =
        "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    const size_t letter_count = sizeof(letters) - 1;
    u8 noise[KEY_LENGTH * 2];

    if (R_FAILED(PS_GenerateRandomBytes(noise, sizeof(noise)))) {
        u64 mix = svcGetSystemTick() ^ osGetTime();
        for (size_t i = 0; i < sizeof(noise); i++) {
            mix ^= mix << 13;
            mix ^= mix >> 7;
            mix ^= mix << 17;
            noise[i] = (u8)(mix ^ svcGetSystemTick());
        }
    }
    for (int i = 0; i < KEY_LENGTH; i++) {
        u16 value = (u16)(noise[i * 2] << 8 | noise[i * 2 + 1]);
        out[i] = letters[value % letter_count];
    }
    out[KEY_LENGTH] = '\0';
}

static bool get_console_key(u32 pid, char *key, size_t key_size, bool *was_new)
{
    char path[96];
    snprintf(path, sizeof(path), LEAF_FOLDER "/acc_%lu_key_3ds.txt", (unsigned long)pid);
    *was_new = false;

    FILE *f = fopen(path, "r");
    if (f) {
        key[0] = '\0';
        if (fgets(key, key_size, f)) {
            key[strcspn(key, "\r\n")] = '\0';
        }
        fclose(f);
        if (strlen(key) >= 8)
            return true;
    }

    random_key(key);
    *was_new = true;
    return save_bytes(path, (const u8 *)key, strlen(key));
}

static size_t to_base64(const u8 *in, size_t len, char *out, size_t out_size)
{
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        u32 chunk = (u32)in[i] << 16;
        if (i + 1 < len) chunk |= (u32)in[i + 1] << 8;
        if (i + 2 < len) chunk |= in[i + 2];
        if (o + 4 >= out_size)
            break;
        out[o++] = table[(chunk >> 18) & 63];
        out[o++] = table[(chunk >> 12) & 63];
        out[o++] = (i + 1 < len) ? table[(chunk >> 6) & 63] : '=';
        out[o++] = (i + 2 < len) ? table[chunk & 63] : '=';
    }
    out[o] = '\0';
    return o;
}

static bool write_sign_in_token(u32 pid, const char *key, const char *country)
{
    char plain[160];
    int len = snprintf(plain, sizeof(plain), "%lu,%s,%s,0,3,0/0/0,0,0",
                       (unsigned long)pid, key, country[0] ? country : "US");
    if (len <= 0 || len >= (int)sizeof(plain))
        return false;

    const char *secret = TOKEN_SECRET;
    size_t secret_len = strlen(secret);
    u8 mixed[160];
    for (int i = 0; i < len; i++)
        mixed[i] = (u8)plain[i] ^ (u8)secret[i % secret_len];

    char encoded[256];
    size_t encoded_len = to_base64(mixed, (size_t)len, encoded, sizeof(encoded));
    memset(plain, 0, sizeof(plain));
    return save_bytes(TOKEN_PATH, (const u8 *)encoded, encoded_len);
}

static bool set_up_sign_in(void)
{
    if (!g_act_ready) {
        ui_log(LOG_BAD, "Could not read your account.");
        return false;
    }

    u8 slot = 0;
    if (R_FAILED(ACT_GetCommonInfo(&slot, sizeof(slot), INFO_TYPE_COMMON_CURRENT_ACCOUNT_SLOT)) || slot == 0) {
        ui_log(LOG_BAD, "No Pretendo account is signed in.");
        return false;
    }

    char mii_url[0x101] = { 0 };
    ACT_GetAccountInfo(mii_url, sizeof(mii_url), ACT_DEFAULT_ACCOUNT, INFO_TYPE_MII_IMAGE_URL);
    if (!strstr(mii_url, "pretendo.cc")) {
        ui_log(LOG_BAD, "This isn't a Pretendo account.");
        ui_log(LOG_BAD, "Switch Nimbus to Pretendo, then try again.");
        return false;
    }

    u32 pid = 0;
    char country[4] = { 0 };
    if (R_FAILED(ACT_GetAccountInfo(&pid, sizeof(pid), ACT_DEFAULT_ACCOUNT, INFO_TYPE_PRINCIPAL_ID)) || pid == 0) {
        ui_log(LOG_BAD, "Could not read your Pretendo ID.");
        return false;
    }
    ACT_GetAccountInfo(country, 3, ACT_DEFAULT_ACCOUNT, INFO_TYPE_COUNTRY_NAME);

    char key[KEY_LENGTH + 44] = { 0 };
    bool was_new = false;
    mkdir(LEAF_FOLDER, 0777);
    if (!get_console_key(pid, key, sizeof(key), &was_new)) {
        ui_log(LOG_BAD, "Could not save this 3DS's key to the SD card.");
        return false;
    }
    bool ok = write_sign_in_token(pid, key, country);
    memset(key, 0, sizeof(key));
    if (!ok) {
        ui_log(LOG_BAD, "Could not save the sign-in file to the SD card.");
        return false;
    }
    ui_log(LOG_GOOD, "Sign-in key %s", was_new ? "created" : "kept");
    return true;
}

typedef enum { SCREEN_MENU, SCREEN_WORKING, SCREEN_RESULT } ScreenState;

typedef struct {
    float x, y, w, h;
    const char *label;
} Button;

static C3D_RenderTarget *g_top;
static C3D_RenderTarget *g_bottom;
static C2D_TextBuf g_text_buf;
static C2D_SpriteSheet g_sprites;
static C2D_Image g_icon;
static bool g_have_icon = false;
static ScreenState g_screen = SCREEN_MENU;
static char g_log[LOG_LINES][LOG_WIDTH];
static int g_log_kind[LOG_LINES];
static int g_log_count = 0;
static char g_title[48] = "";
static bool g_last_ok = false;
static bool g_network_ok = false;
static bool g_outdated = false;

#define COLOR_GREEN   C2D_Color32(90, 200, 0, 255)
#define COLOR_DGREEN  C2D_Color32(60, 170, 0, 255)
#define COLOR_BG      C2D_Color32(240, 240, 240, 255)
#define COLOR_WHITE   C2D_Color32(255, 255, 255, 255)
#define COLOR_TEXT    C2D_Color32(50, 50, 50, 255)
#define COLOR_GREY    C2D_Color32(130, 130, 130, 255)
#define COLOR_RED     C2D_Color32(210, 40, 40, 255)
#define COLOR_ORANGE  C2D_Color32(230, 130, 0, 255)
#define COLOR_SHADOW  C2D_Color32(0, 0, 0, 40)

static const Button g_menu_buttons[] = {
    { 20, 30, 280, 52, "Install LeafVerse" },
    { 20, 98, 280, 44, "Put Pretendo's Juxt back" },
    { 20, 158, 280, 44, "Exit" },
};
static const Button g_result_buttons[] = {
    { 20, 70, 280, 52, "Restart now" },
    { 20, 138, 280, 44, "Back" },
};

static void draw_text(const char *str, float x, float y, float size, u32 color, bool centered, float width)
{
    C2D_Text text;
    C2D_TextParse(&text, g_text_buf, str);
    C2D_TextOptimize(&text);
    if (centered) {
        float w = 0, h = 0;
        C2D_TextGetDimensions(&text, size, size, &w, &h);
        x += (width - w) / 2.0f;
    }
    C2D_DrawText(&text, C2D_WithColor, x, y, 0.5f, size, size, color);
}

static void draw_button(const Button *b, u32 fill, u32 text_color, float text_size)
{
    C2D_DrawRectSolid(b->x, b->y + 3, 0.4f, b->w, b->h, COLOR_SHADOW);
    C2D_DrawRectSolid(b->x, b->y, 0.45f, b->w, b->h, fill);
    draw_text(b->label, b->x, b->y + (b->h - 30.0f * text_size) / 2.0f, text_size, text_color, true, b->w);
}

static void draw_top(void)
{
    C2D_TargetClear(g_top, COLOR_BG);
    C2D_SceneBegin(g_top);
    C2D_DrawRectSolid(0, 0, 0.3f, 400, 52, COLOR_GREEN);
    if (g_have_icon)
        C2D_DrawImageAt(g_icon, 10, 4, 0.5f, NULL, 0.7f, 0.7f);
    draw_text("LeafVerse Patcher", g_have_icon ? 60.0f : 14.0f, 12, 0.75f, COLOR_WHITE, false, 0);
    draw_text("v" APP_VERSION, 340, 20, 0.5f, COLOR_WHITE, false, 0);

    C2D_DrawRectSolid(10, 62, 0.3f, 380, 150, COLOR_WHITE);
    if (g_screen == SCREEN_MENU) {
        draw_text("Welcome to LeafVerse!", 22, 72, 0.65f, COLOR_DGREEN, false, 0);
        draw_text("This puts LeafVerse in the Miiverse app.", 22, 102, 0.5f, COLOR_TEXT, false, 0);
        draw_text("You need Luma3DS with game patching on,", 22, 122, 0.5f, COLOR_TEXT, false, 0);
        draw_text("and Nimbus set to Pretendo.", 22, 140, 0.5f, COLOR_TEXT, false, 0);
        draw_text("Never delete sd:/leaf/. It holds this", 22, 166, 0.5f, COLOR_GREY, false, 0);
        draw_text("3DS's LeafVerse key.", 22, 184, 0.5f, COLOR_GREY, false, 0);
    } else {
        u32 title_color = COLOR_DGREEN;
        if (g_screen == SCREEN_RESULT && !g_last_ok)
            title_color = COLOR_RED;
        draw_text(g_title, 22, 68, 0.6f, title_color, false, 0);
        for (int i = 0; i < g_log_count; i++) {
            u32 color = COLOR_TEXT;
            if (g_log_kind[i] == LOG_GOOD) color = COLOR_DGREEN;
            else if (g_log_kind[i] == LOG_BAD) color = COLOR_RED;
            else if (g_log_kind[i] == LOG_WARN) color = COLOR_ORANGE;
            draw_text(g_log[i], 22, 92 + i * 12.5f, 0.46f, color, false, 0);
        }
    }
    if (!g_network_ok)
        draw_text("Network could not start. Check your Wi-Fi.", 0, 218, 0.45f, COLOR_RED, true, 400);
    else if (g_outdated)
        draw_text("Update available! Get the new patcher on GitHub.", 0, 218, 0.45f, COLOR_ORANGE, true, 400);
    else
        draw_text("leafverse.streetisreal.com", 0, 218, 0.45f, COLOR_GREY, true, 400);
}

static void draw_bottom(void)
{
    C2D_TargetClear(g_bottom, COLOR_BG);
    C2D_SceneBegin(g_bottom);
    if (g_screen == SCREEN_MENU) {
        draw_button(&g_menu_buttons[0], g_network_ok ? COLOR_GREEN : COLOR_GREY, COLOR_WHITE, 0.7f);
        draw_button(&g_menu_buttons[1], COLOR_WHITE, g_network_ok ? COLOR_TEXT : COLOR_GREY, 0.6f);
        draw_button(&g_menu_buttons[2], COLOR_WHITE, COLOR_TEXT, 0.6f);
        draw_text("A: Install    X: Juxt    START: Exit", 0, 216, 0.45f, COLOR_GREY, true, 320);
    } else if (g_screen == SCREEN_WORKING) {
        draw_text("Working...", 0, 90, 0.8f, COLOR_DGREEN, true, 320);
        draw_text("Don't turn off your 3DS.", 0, 130, 0.55f, COLOR_TEXT, true, 320);
    } else {
        if (g_last_ok) {
            draw_text("Restart to finish.", 0, 30, 0.6f, COLOR_TEXT, true, 320);
            draw_button(&g_result_buttons[0], COLOR_GREEN, COLOR_WHITE, 0.7f);
        } else {
            draw_text("Nothing else was changed.", 0, 30, 0.6f, COLOR_TEXT, true, 320);
        }
        draw_button(&g_result_buttons[1], COLOR_WHITE, COLOR_TEXT, 0.6f);
        draw_text(g_last_ok ? "A: Restart    B: Back" : "B: Back", 0, 216, 0.45f, COLOR_GREY, true, 320);
    }
}

static void draw_frame(void)
{
    C2D_TextBufClear(g_text_buf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    draw_top();
    draw_bottom();
    C3D_FrameEnd(0);
}

static void ui_log(int kind, const char *fmt, ...)
{
    if (g_log_count == LOG_LINES) {
        memmove(g_log[0], g_log[1], sizeof(g_log[0]) * (LOG_LINES - 1));
        memmove(&g_log_kind[0], &g_log_kind[1], sizeof(int) * (LOG_LINES - 1));
        g_log_count--;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(g_log[g_log_count], LOG_WIDTH, fmt, args);
    va_end(args);
    g_log_kind[g_log_count] = kind;
    g_log_count++;
    draw_frame();
}

static bool tapped(const Button *b, touchPosition t)
{
    return t.px >= b->x && t.px <= b->x + b->w && t.py >= b->y && t.py <= b->y + b->h;
}

static void check_for_update(void)
{
    char bytes[32];
    Download dl = { .bytes = (u8 *)bytes, .used = 0, .size = sizeof(bytes) - 1 };
    char why[128] = "";
    if (!download_once(PATCH_URL "latest_version.txt", &dl, why, sizeof(why)))
        return;
    size_t len = dl.used;
    while (len > 0 && (bytes[len - 1] == '\n' || bytes[len - 1] == '\r' || bytes[len - 1] == ' '))
        len--;
    const char *mine = "v" APP_VERSION;
    if (len > 0 && (strlen(mine) != len || memcmp(bytes, mine, len) != 0))
        g_outdated = true;
}

static void run_job(bool install)
{
    g_log_count = 0;
    g_screen = SCREEN_WORKING;
    snprintf(g_title, sizeof(g_title), "%s", install ? "Installing LeafVerse..." : "Putting Juxt back...");
    draw_frame();

    bool ok = install ? (set_up_sign_in() && install_sd_files("")) : install_sd_files("juxt/");
    g_last_ok = ok;
    if (ok && install) {
        snprintf(g_title, sizeof(g_title), "LeafVerse is installed!");
        ui_log(LOG_NORMAL, "After restarting, open Miiverse, sign in");
        ui_log(LOG_NORMAL, "and tap Link this console.");
    } else if (ok) {
        snprintf(g_title, sizeof(g_title), "Juxt is back.");
        ui_log(LOG_NORMAL, "Your LeafVerse key in sd:/leaf/ was kept.");
    } else {
        snprintf(g_title, sizeof(g_title), "Something went wrong");
    }
    g_screen = SCREEN_RESULT;
}

int main(void)
{
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    g_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    g_bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_text_buf = C2D_TextBufNew(4096);
    romfsInit();
    psInit();

    g_sprites = C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x");
    if (g_sprites) {
        g_icon = C2D_SpriteSheetGetImage(g_sprites, 0);
        g_have_icon = true;
    }

    g_soc_buffer = memalign(0x1000, SOC_BUFFER_SIZE);
    if (g_soc_buffer && R_SUCCEEDED(socInit(g_soc_buffer, SOC_BUFFER_SIZE)))
        g_network_ok = true;
    if (g_network_ok)
        curl_global_init(CURL_GLOBAL_DEFAULT);
    start_account_service();
    if (g_network_ok)
        check_for_update();

    bool running = true;
    while (running && aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown();
        touchPosition touch = { 0 };
        bool touched = false;
        if (down & KEY_TOUCH) {
            hidTouchRead(&touch);
            touched = true;
        }

        if (g_screen == SCREEN_MENU) {
            if ((down & KEY_START) || (touched && tapped(&g_menu_buttons[2], touch)))
                running = false;
            else if (g_network_ok && ((down & KEY_A) || (touched && tapped(&g_menu_buttons[0], touch))))
                run_job(true);
            else if (g_network_ok && ((down & KEY_X) || (touched && tapped(&g_menu_buttons[1], touch))))
                run_job(false);
        } else if (g_screen == SCREEN_RESULT) {
            if (g_last_ok && ((down & KEY_A) || (touched && tapped(&g_result_buttons[0], touch)))) {
                g_screen = SCREEN_WORKING;
                snprintf(g_title, sizeof(g_title), "Restarting...");
                draw_frame();
                svcSleepThread(300000000LL);
                APT_HardwareResetAsync();
                running = false;
            } else if ((down & KEY_B) || (touched && tapped(&g_result_buttons[1], touch))) {
                g_screen = SCREEN_MENU;
            }
        }
        if (running)
            draw_frame();
    }

    if (g_act_ready || g_act_buffer)
        stop_account_service();
    if (g_network_ok) {
        curl_global_cleanup();
        socExit();
    }
    free(g_soc_buffer);
    if (g_sprites)
        C2D_SpriteSheetFree(g_sprites);
    C2D_TextBufDelete(g_text_buf);
    psExit();
    romfsExit();
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
