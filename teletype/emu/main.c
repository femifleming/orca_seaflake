// Orca Seaflake TT: the emulator for Windows and Linux (and the Mac's --shot tool).
//
// The Mac app is SwiftUI (App.swift, Flash.swift); this is the same emulator
// core (tt_emu.c + the firmware's own code) in an SDL2 window, so it runs on
// Windows and Linux too.
//
// Left: the Teletype OLED (6x). Below it: TR 1-4, CV 1-4 and ER-301 ports
// 1-26. Right: everything sent on the I2C bus, the Teletype commands that
// sent it, and the MIDI the Disting EX would play. That MIDI also goes out
// (midi_port.c): a virtual port "Orca Seaflake TT" on macOS and Linux (ALSA),
// a chosen output port on Windows (Windows has no virtual ports).
//
// Emulator keys: F12 then a letter (the firmware ignores F11 and F12), and
// cmd + the same letter on a Mac. F11 = the front-panel button.

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "font.h"
#include "midi_port.h"
#include "seaflake/sf.h"
#include "tt_emu.h"

#ifdef _WIN32
#include <direct.h>
#define popen _popen
#define pclose _pclose
#define PATH_SEP "\\"
// two kernel32 calls, declared here so windows.h stays out of the firmware's namespace
__declspec(dllimport) unsigned long __stdcall GetLogicalDrives(void);
__declspec(dllimport) unsigned int __stdcall GetDriveTypeA(const char *root);
#define DRIVE_REMOVABLE 2
#else
#include <dirent.h>
#define PATH_SEP "/"
#endif

#define SCALE 6
#define PAD 24
#define LOG_W 540
#define WIN_W (PAD + EMU_W * SCALE + PAD + LOG_W + PAD)
#define WIN_H 760
#define LOG_LINES 400

static SDL_Renderer *ren;
static char data_dir[1024], res_dir[1024];

// colours: the OLED warm white on black, Orca-ish accents (the Mac app's palette)
static const SDL_Color bg = { 12, 12, 14, 255 };
static const SDL_Color dim = { 90, 90, 96, 255 };
static const SDL_Color txt = { 220, 220, 220, 255 };
static const SDL_Color cyan = { 114, 222, 194, 255 };
static const SDL_Color orange = { 255, 184, 0, 255 };
static const SDL_Color pink = { 255, 110, 160, 255 };

static struct {
    int kind;
    char text[100];
} logbuf[LOG_LINES];
static int log_head, log_count;
static bool log_paused;
static SDL_mutex *log_lock;

static void add_log(int kind, const char *text) {
    if (log_lock) SDL_LockMutex(log_lock);
    if (!log_paused || kind == 3) {
        logbuf[log_head].kind = kind;
        snprintf(logbuf[log_head].text, sizeof(logbuf[0].text), "%s", text);
        log_head = (log_head + 1) % LOG_LINES;
        if (log_count < LOG_LINES) log_count++;
    }
    if (log_lock) SDL_UnlockMutex(log_lock);
}

static bool exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

////////////////////////////////////////////////////////////////////////////
// settings: one value per file in the data folder

static void setting_path(char *out, int max, const char *name) {
    snprintf(out, max, "%s" PATH_SEP "%s", data_dir, name);
}

static bool setting_get(const char *name, char *out, int max) {
    char p[1200];
    setting_path(p, sizeof p, name);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    if (!fgets(out, max, f)) out[0] = 0;
    out[strcspn(out, "\r\n")] = 0;
    fclose(f);
    return true;
}

static void setting_put(const char *name, const char *value) {
    char p[1200];
    setting_path(p, sizeof p, name);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fputs(value, f);
    fclose(f);
}

////////////////////////////////////////////////////////////////////////////
// firmware flasher: finds a Teletype in its bootloader with dfu-programmer
// (the same commands as monome's update_firmware.command)

enum { FL_NO_TOOL, FL_WAITING, FL_FOUND, FL_CONFIRM, FL_FLASHING, FL_DONE, FL_FAILED };
static volatile int fl_state = FL_WAITING;
static char fl_tool[1100], fl_hex[1200];

// run a command, log its output; true if it exited 0
static bool run_logged(const char *cmd, bool quiet) {
    FILE *f = popen(cmd, "r");
    if (!f) return false;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!quiet && line[0]) add_log(3, line);
    }
    return pclose(f) == 0;
}

static void find_flasher(void) {
    char p[1200];
    fl_tool[0] = 0;
#ifdef _WIN32
    // dfu-programmer.exe next to the emulator, else on the PATH
    snprintf(p, sizeof p, "%sdfu-programmer.exe", res_dir);
    if (exists(p)) snprintf(fl_tool, sizeof fl_tool, "\"%s\"", p);
    else if (run_logged("dfu-programmer --version 2>&1", true)) snprintf(fl_tool, sizeof fl_tool, "dfu-programmer");
#else
    const char *tools[] = { "/opt/homebrew/bin/dfu-programmer", "/usr/local/bin/dfu-programmer",
                            "/opt/local/bin/dfu-programmer", "/usr/bin/dfu-programmer" };
    for (int i = 0; i < 4 && !fl_tool[0]; i++)
        if (access(tools[i], X_OK) == 0) snprintf(fl_tool, sizeof fl_tool, "'%s'", tools[i]);
    if (!fl_tool[0] && run_logged("dfu-programmer --version 2>&1", true))
        snprintf(fl_tool, sizeof fl_tool, "dfu-programmer");
#endif
    // the hex next to the emulator, or dist/ next to emu/
    fl_hex[0] = 0;
    const char *tries[] = { "orca-seaflake-teletype.hex", ".." PATH_SEP "dist" PATH_SEP "orca-seaflake-teletype.hex",
                            ".." PATH_SEP "Resources" PATH_SEP "orca-seaflake-teletype.hex" };
    for (int i = 0; i < 3 && !fl_hex[0]; i++) {
        snprintf(p, sizeof p, "%s%s", res_dir, tries[i]);
        if (exists(p)) snprintf(fl_hex, sizeof fl_hex, "%s", p);
    }
    if (!fl_tool[0]) fl_state = FL_NO_TOOL;
}

static int flash_thread(void *arg) {
    (void)arg;
    char cmd[2600];
    add_log(3, "FLASHING ORCA SEAFLAKE ONTO THE TELETYPE...");
    snprintf(cmd, sizeof cmd, "%s at32uc3b0512 erase 2>&1", fl_tool);
    add_log(3, "1/3 ERASE");
    bool ok = run_logged(cmd, false);
    if (ok) {
        add_log(3, "2/3 FLASH");
        snprintf(cmd, sizeof cmd, "%s at32uc3b0512 flash \"%s\" --suppress-bootloader-mem 2>&1", fl_tool, fl_hex);
        ok = run_logged(cmd, false);
    }
    if (ok) {
        add_log(3, "3/3 START");
        snprintf(cmd, sizeof cmd, "%s at32uc3b0512 start 2>&1", fl_tool);
        run_logged(cmd, false);
        add_log(3, "DONE. THE TELETYPE RESTARTS INTO ORCA SEAFLAKE.");
        add_log(3, "FIRST START: PRESS THE FRONT BUTTON WHEN IT ASKS (CLEARS SCENE MEMORY).");
    }
    else
        add_log(3, "FLASHING FAILED - SEE THE LINES ABOVE. THE TELETYPE STAYS IN ITS BOOTLOADER; TRY AGAIN.");
    fl_state = ok ? FL_DONE : FL_FAILED;
    return 0;
}

// every 2 s: is a Teletype bootloader on USB?
static int watch_thread(void *arg) {
    (void)arg;
    char cmd[1400];
    snprintf(cmd, sizeof cmd, "%s at32uc3b0512 get bootloader-version 2>&1", fl_tool);
    for (;;) {
        int st = fl_state;
        if (st == FL_WAITING || st == FL_FOUND || st == FL_DONE || st == FL_FAILED) {
            bool found = run_logged(cmd, true);
            st = fl_state;
            if (found && st == FL_WAITING) {
                fl_state = FL_FOUND;
                add_log(3, "TELETYPE BOOTLOADER FOUND ON USB. F12 U TO FLASH ORCA SEAFLAKE.");
            }
            else if (!found && (st == FL_FOUND || st == FL_DONE || st == FL_FAILED))
                fl_state = FL_WAITING;
        }
        SDL_Delay(2000);
    }
    return 0;
}

static void flash_request(void) {
    if (fl_state == FL_FOUND || fl_state == FL_FAILED) {
        if (!fl_hex[0])
            add_log(3, "NO FIRMWARE FILE NEXT TO THE EMULATOR (ORCA-SEAFLAKE-TELETYPE.HEX)");
        else {
            fl_state = FL_CONFIRM;
            add_log(3, "FLASH? THIS ERASES THE TELETYPE: BACK UP SCENES TO USB FIRST.");
            add_log(3, "PRESS Y TO FLASH, ANY OTHER KEY TO CANCEL.");
        }
    }
    else if (fl_state == FL_NO_TOOL)
#if defined(_WIN32)
        add_log(3, "INSTALL DFU-PROGRAMMER FIRST (PUT DFU-PROGRAMMER.EXE NEXT TO THE EMULATOR, SEE THE MANUAL)");
#elif defined(__APPLE__)
        add_log(3, "INSTALL THE FLASHER FIRST: BREW INSTALL DFU-PROGRAMMER");
#else
        add_log(3, "INSTALL THE FLASHER FIRST: SUDO APT INSTALL DFU-PROGRAMMER (OR YOUR DISTRIBUTION'S PACKAGE)");
#endif
    else
        add_log(3, "NO TELETYPE BOOTLOADER: HOLD THE FRONT BUTTON WHILE POWERING ON, USB A-A CABLE");
}

////////////////////////////////////////////////////////////////////////////
// USB stick for export: the first removable volume, else the data folder

static bool find_stick(char *out, int max) {
#if defined(_WIN32)
    unsigned long drives = GetLogicalDrives();
    for (int d = 3; d < 26; d++) {
        char root[4] = { (char)('A' + d), ':', '\\', 0 };
        if ((drives & (1u << d)) && GetDriveTypeA(root) == DRIVE_REMOVABLE) {
            snprintf(out, max, "%c:", 'A' + d);
            return true;
        }
    }
    return false;
#else
    char roots[3][300];
    int n = 0;
#if defined(__APPLE__)
    snprintf(roots[n++], 300, "/Volumes");
#else
    const char *user = getenv("USER");
    if (user) {
        snprintf(roots[n++], 300, "/media/%s", user);
        snprintf(roots[n++], 300, "/run/media/%s", user);
    }
    snprintf(roots[n++], 300, "/media");
#endif
    for (int i = 0; i < n; i++) {
        DIR *v = opendir(roots[i]);
        if (!v) continue;
        struct dirent *e;
        while ((e = readdir(v))) {
            if (e->d_name[0] == '.') continue;
            char p[700];
            snprintf(p, sizeof p, "%s/%s", roots[i], e->d_name);
            struct stat st, rootst;
            // skip the system disk (macOS lists it in /Volumes too) and plain files
            if (stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
            if (!stat("/", &rootst) && st.st_dev == rootst.st_dev) continue;
            snprintf(out, max, "%s", p);
            closedir(v);
            return true;
        }
        closedir(v);
    }
    return false;
#endif
}

static void export_now(void) {
    char d[1200], sum[300];
    if (!find_stick(d, sizeof d)) {
        snprintf(d, sizeof d, "%s" PATH_SEP "export", data_dir);
#ifdef _WIN32
        _mkdir(d);
#else
        mkdir(d, 0755);
#endif
        add_log(3, "NO USB STICK FOUND: EXPORTING TO THE DATA FOLDER");
    }
    emu_export_dir(d, sum, sizeof sum);
    add_log(3, sum);
}

////////////////////////////////////////////////////////////////////////////
// drawing with the Teletype's own font

static void color(SDL_Color c) {
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
}

static void rect(int x, int y, int w, int h) {
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(ren, &r);
}

static void frame(int x, int y, int w, int h) {
    SDL_Rect r = { x, y, w, h };
    SDL_RenderDrawRect(ren, &r);
}

// fixed 6 px cells, px = pixel size
static void text(int x, int y, const char *s, int px, SDL_Color c) {
    color(c);
    for (; *s; s++, x += 6 * px) {
        unsigned char ch = *s;
        if (ch < 0x21 || ch > 0x7e) continue;
        const glyph_t *g = &font_data[ch - FONT_ASCII_OFFSET];
        int w = FONT_CHARW - g->first - g->last, off = (6 - w) / 2;
        for (int i = 0; i < w; i++) {
            uint8_t bits = g->data[g->first + i];
            for (int j = 0; j < 8; j++)
                if (bits & (1 << j)) rect(x + (off + i) * px, y + j * px, px, px);
        }
    }
}

////////////////////////////////////////////////////////////////////////////
// help: the manual's tables (docs/manual/keys.tsv, ops.tsv, flashing.txt),
// shipped next to the emulator

#define HELP_MAX 1500
#define HELP_COLS 222
static char *help_lines[4][HELP_MAX];
static int help_n[4], help_page = -1, help_top;
static const char *const help_titles[4] = { "EMULATOR", "KEYS", "OPERATORS", "FLASHING" };

static void help_add(int page, const char *s, int indent) {
    // wrap at HELP_COLS, continuation lines indented
    int len = (int)strlen(s), first = 1;
    while (help_n[page] < HELP_MAX) {
        int room = HELP_COLS - (first ? 0 : indent);
        int take = len;
        if (take > room) {
            take = room;
            while (take > 20 && s[take] != ' ') take--;
        }
        char *line = malloc(HELP_COLS + 2);
        snprintf(line, HELP_COLS + 2, "%*s%.*s", first ? 0 : indent, "", take, s);
        help_lines[page][help_n[page]++] = line;
        s += take;
        len -= take;
        while (*s == ' ') s++, len--;
        if (len <= 0) break;
        first = 0;
    }
}

static FILE *open_res(const char *name) {
    char p[1300];
    const char *tries[] = { "", ".." PATH_SEP "docs" PATH_SEP "manual" PATH_SEP,
                            ".." PATH_SEP "Resources" PATH_SEP };
    for (int i = 0; i < 3; i++) {
        snprintf(p, sizeof p, "%s%s%s", res_dir, tries[i], name);
        FILE *f = fopen(p, "rb");
        if (f) return f;
    }
    return NULL;
}

static void help_load(void) {
    static const char *const emu_keys[] = {
        "F12 THEN A LETTER (OR CMD + THE LETTER ON A MAC): THE EMULATOR'S OWN COMMANDS. THE FIRMWARE NEVER USES F11 OR F12.",
        "",
        "F11            THE FRONT-PANEL BUTTON (LOAD PATCH: PICK A SLOT WITH THE ARROWS, F11 AGAIN LOADS IT)",
        "F12 H          THIS HELP (TAB / SHIFT+TAB: NEXT / PREVIOUS PAGE, ARROWS / PAGE UP / PAGE DOWN SCROLL, ESC CLOSES)",
        "F12 M          MIDI OUT: NEXT PORT. WINDOWS: THE OUTPUT PORT TO PLAY (A SYNTH, AN INTERFACE OR A LOOPMIDI PORT);",
        "               LINUX: CONNECT THE ALSA PORT \"ORCA SEAFLAKE TT\" TO A SYNTH (OR CONNECT IT YOURSELF WITH ACONNECT / QJACKCTL)",
        "F12 I          IMPORT SFSCAN.TXT + SFPATCH.TXT FROM A USB STICK (THE MODULE'S SCAN, PATCHES AND SONGS)",
        "F12 E          EXPORT SFSCAN.TXT + SFPATCH.TXT TO A USB STICK (READ FROM USB ON THE MODULE LOADS THEM)",
        "F12 U          FLASH THE TELETYPE (NEEDS DFU-PROGRAMMER AND THE TELETYPE IN ITS BOOTLOADER)",
        "F12 D          THE SCREENSAVER NOW (ANY KEY WAKES IT)",
        "F12 L / P      CLEAR / PAUSE THE I2C LOG",
        "F12 Q          QUIT (PATCHES AND SONGS ARE ALREADY SAVED)",
        "",
        "PATCHES, SONGS AND SCENES ARE SAVED IN:",
    };
    for (unsigned i = 0; i < sizeof emu_keys / sizeof emu_keys[0]; i++) help_add(0, emu_keys[i], 15);
    help_add(0, data_dir, 0);

    char line[1200];
    FILE *f = open_res("keys.tsv");
    if (f) {
        int row = 0;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (row++ == 0) continue;  // header
            char *key = strtok(line, "\t"), *where = strtok(NULL, "\t"), *does = strtok(NULL, "\t");
            if (!key || !does) continue;
            char out[1300];
            snprintf(out, sizeof out, "%-34s %-12s %s", key, where ? where : "", does);
            help_add(1, out, 48);
        }
        fclose(f);
    }
    else
        help_add(1, "KEYS.TSV IS MISSING (IT SHIPS NEXT TO THE EMULATOR)", 0);

    f = open_res("ops.tsv");
    if (f) {
        int row = 0;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (row++ == 0) continue;
            char *c[6] = { 0 };
            char *p = line;
            for (int i = 0; i < 6 && p; i++) {
                c[i] = p;
                p = strchr(p, '\t');
                if (p) *p++ = 0;
            }
            if (!c[5]) continue;
            char out[1300];
            snprintf(out, sizeof out, "%-3s %-22s %-16s %s  [IN: %s  OUT: %s]", c[0], c[1], c[2], c[5], c[3], c[4]);
            help_add(2, out, 44);
        }
        fclose(f);
    }
    else
        help_add(2, "OPS.TSV IS MISSING (IT SHIPS NEXT TO THE EMULATOR)", 0);

    f = open_res("flashing.txt");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            help_add(3, line, 3);
        }
        fclose(f);
    }
    else
        help_add(3, "FLASHING.TXT IS MISSING (IT SHIPS NEXT TO THE EMULATOR)", 0);
}

static int help_rows(void) {
    return (WIN_H - PAD * 2 - 40) / 12;
}

static void draw_help(void) {
    color(bg);
    SDL_RenderClear(ren);
    int x = PAD;
    for (int p = 0; p < 4; p++) {
        text(x, PAD, help_titles[p], 2, p == help_page ? cyan : dim);
        x += ((int)strlen(help_titles[p]) + 2) * 12;
    }
    text(WIN_W - PAD - 6 * 46, PAD + 4, "TAB NEXT PAGE  ARROWS SCROLL  ESC CLOSE", 1, dim);
    int rows = help_rows();
    for (int r = 0; r < rows && help_top + r < help_n[help_page]; r++)
        text(PAD, PAD + 32 + r * 12, help_lines[help_page][help_top + r], 1, r + help_top == 0 && help_page == 0 ? cyan : txt);
    SDL_RenderPresent(ren);
}

static void help_key(SDL_Scancode sc, SDL_Keymod km) {
    int rows = help_rows(), maxtop = help_n[help_page] - rows;
    if (maxtop < 0) maxtop = 0;
    switch (sc) {
        case SDL_SCANCODE_ESCAPE: help_page = -1; return;
        case SDL_SCANCODE_TAB:
            help_page = (help_page + ((km & KMOD_SHIFT) ? 3 : 1)) % 4;
            help_top = 0;
            return;
        case SDL_SCANCODE_DOWN: help_top++; break;
        case SDL_SCANCODE_UP: help_top--; break;
        case SDL_SCANCODE_PAGEDOWN:
        case SDL_SCANCODE_SPACE: help_top += rows - 2; break;
        case SDL_SCANCODE_PAGEUP: help_top -= rows - 2; break;
        case SDL_SCANCODE_HOME: help_top = 0; break;
        case SDL_SCANCODE_END: help_top = maxtop; break;
        case SDL_SCANCODE_LEFT: help_page = (help_page + 3) % 4; help_top = 0; return;
        case SDL_SCANCODE_RIGHT: help_page = (help_page + 1) % 4; help_top = 0; return;
        default: break;
    }
    if (help_top > maxtop) help_top = maxtop;
    if (help_top < 0) help_top = 0;
}

////////////////////////////////////////////////////////////////////////////

static bool menu_open;  // F12 pressed, waiting for the letter

static void draw(void) {
    if (help_page >= 0) {
        draw_help();
        return;
    }
    color(bg);
    SDL_RenderClear(ren);

    // OLED
    const uint8_t *fb = emu_framebuffer();
    int ox = PAD, oy = PAD + 28;
    text(ox, PAD, "ORCA SEAFLAKE", 2, cyan);
    color((SDL_Color){ 40, 40, 44, 255 });
    frame(ox - 4, oy - 4, EMU_W * SCALE + 8, EMU_H * SCALE + 8);
    for (int y = 0; y < EMU_H; y++)
        for (int x = 0; x < EMU_W; x++) {
            uint8_t v = fb[y * EMU_W + x];
            if (!v) continue;
            // the OLED's 16 levels, warm white
            int l = v * 17;
            SDL_SetRenderDrawColor(ren, l, l * 245 / 255, l * 225 / 255, 255);
            rect(ox + x * SCALE, oy + y * SCALE, SCALE - 1, SCALE - 1);
        }

    // Teletype outputs
    int py = oy + EMU_H * SCALE + 30;
    char s[64];
    for (int i = 0; i < 4; i++) {
        int x = ox + i * 190;
        snprintf(s, sizeof(s), "TR%d", i + 1);
        text(x, py, s, 2, dim);
        color(emu_tr(i) ? orange : (SDL_Color){ 50, 50, 54, 255 });
        rect(x + 50, py, 16, 16);
        int16_t cv = emu_cv(i);
        snprintf(s, sizeof(s), "CV%d %5.2fV", i + 1, cv * 10.0 / 16384.0);
        text(x, py + 28, s, 2, dim);
        color((SDL_Color){ 40, 40, 44, 255 });
        rect(x, py + 50, 160, 8);
        color(cyan);
        if (cv > 0) rect(x, py + 50, cv * 160 / 16384, 8);
    }

    // ER-301 ports
    int ey = py + 80;
    text(ox, ey, "ER-301 PORTS (SC.TR / SC.CV)", 2, dim);
    for (int p = 1; p <= 26; p++) {
        int x = ox + ((p - 1) % 13) * 59, y = ey + 26 + ((p - 1) / 13) * 46;
        bool seen = emu_er_seen(p) != 0;
        snprintf(s, sizeof(s), "%c%d", 'a' + p - 1, p);
        text(x, y, s, 1, seen ? txt : dim);
        color(emu_er_tr(p) ? orange : (SDL_Color){ 50, 50, 54, 255 });
        rect(x, y + 12, 12, 12);
        int16_t cv = emu_er_cv(p);
        color((SDL_Color){ 40, 40, 44, 255 });
        rect(x + 16, y + 12, 36, 12);
        color(pink);
        int w = cv * 36 / 16384;
        if (w > 0) rect(x + 16, y + 12, w > 36 ? 36 : w, 12);
    }

    // flasher
    int fy = ey + 26 + 2 * 46 + 8;
    const char *ft = "";
    SDL_Color fc = dim;
    switch (fl_state) {
        case FL_NO_TOOL: ft = "FLASHER: INSTALL DFU-PROGRAMMER (F12 H, FLASHING)"; fc = orange; break;
        case FL_WAITING: ft = "FLASHER: NO TELETYPE BOOTLOADER ON USB (F12 H, FLASHING)"; break;
        case FL_FOUND: ft = "FLASHER: TELETYPE FOUND - F12 U TO FLASH"; fc = cyan; break;
        case FL_CONFIRM: ft = "ERASES THE TELETYPE (SCENES + PATCHES). Y = FLASH, OTHER KEY = CANCEL"; fc = orange; break;
        case FL_FLASHING: ft = "FLASHING... DO NOT UNPLUG"; fc = orange; break;
        case FL_DONE: ft = "FLASHER: DONE - TELETYPE RESTARTED"; fc = cyan; break;
        case FL_FAILED: ft = "FLASHER: FAILED - SEE LOG, F12 U TO RETRY"; fc = pink; break;
    }
    text(ox, fy, ft, 1, fc);
    if (fl_state == FL_CONFIRM) {
        color(orange);
        frame(ox - 6, fy - 6, EMU_W * SCALE + 12, 20);
    }

    // log
    int lx = PAD + EMU_W * SCALE + PAD;
    text(lx, PAD, log_paused ? "I2C LOG (PAUSED)" : "I2C LOG", 2, log_paused ? orange : dim);
    snprintf(s, sizeof(s), "%s %d BPM  F%u", emu_playing() ? "PLAY" : "STOP", emu_bpm(), emu_frame());
    text(lx + 230, PAD, s, 2, emu_playing() ? cyan : dim);
    int rows = (WIN_H - PAD * 3 - 28 - 54) / 12;
    SDL_LockMutex(log_lock);
    for (int r = 0; r < rows && r < log_count; r++) {
        int i = (log_head - 1 - r + LOG_LINES) % LOG_LINES;
        SDL_Color c = logbuf[i].kind == 0 ? cyan : logbuf[i].kind == 2 ? orange : dim;
        char t[91];
        snprintf(t, sizeof(t), "%s", logbuf[i].text);
        text(lx, PAD + 28 + r * 12, t, 1, c);
    }
    SDL_UnlockMutex(log_lock);
    if (menu_open)
        text(lx, WIN_H - PAD - 42, "F12: H HELP  M MIDI  I IMPORT  E EXPORT  U FLASH  D DREAM  L CLEAR  P PAUSE  Q QUIT", 1, cyan);
    else
        text(lx, WIN_H - PAD - 42, "F12 THEN H: HELP AND THE EMULATOR'S KEYS   F11 FRONT BUTTON", 1, dim);
    text(lx, WIN_H - PAD - 28, "F12 I IMPORT USB  F12 E EXPORT  F12 U FLASH  F12 D DREAM", 1, dim);
    char m[100];
    snprintf(m, sizeof m, "%.89s", midi_port_status());
    text(lx, WIN_H - PAD - 14, m, 1, dim);

    SDL_RenderPresent(ren);
}

////////////////////////////////////////////////////////////////////////////

static uint8_t hid_mod(SDL_Keymod k) {
    uint8_t m = 0;
    if (k & KMOD_LCTRL) m |= 0x01;
    if (k & KMOD_LSHIFT) m |= 0x02;
    if (k & KMOD_LALT) m |= 0x04;
    if (k & KMOD_LGUI) m |= 0x08;
    if (k & KMOD_RCTRL) m |= 0x10;
    if (k & KMOD_RSHIFT) m |= 0x20;
    if (k & KMOD_RALT) m |= 0x40;
    if (k & KMOD_RGUI) m |= 0x80;
    return m;
}

static uint32_t now_ms(void) {
    return SDL_GetTicks();
}

// an emulator command (F12 + letter, or cmd + letter on a Mac); false = not one
static bool command(SDL_Scancode sc, bool *run) {
    char sum[300];
    switch (sc) {
        case SDL_SCANCODE_Q: *run = false; return true;
        case SDL_SCANCODE_H:
        case SDL_SCANCODE_SLASH: help_page = 0; help_top = 0; return true;
        case SDL_SCANCODE_U:
        case SDL_SCANCODE_F: flash_request(); return true;
        case SDL_SCANCODE_D:
            emu_set_idle(5 * 60 * 1000);  // the screensaver, now (any key wakes it)
            add_log(3, "SCREENSAVER NOW (ANY KEY WAKES IT)");
            return true;
        case SDL_SCANCODE_I:
            emu_import_usb(sum, sizeof sum);
            add_log(3, sum);
            return true;
        case SDL_SCANCODE_E: export_now(); return true;
        case SDL_SCANCODE_B: emu_front(); return true;
        case SDL_SCANCODE_M: {
            const char *name = midi_port_next();
            if (name) setting_put("midi-port.txt", name);
            add_log(3, midi_port_status());
            return true;
        }
        case SDL_SCANCODE_L: log_count = 0; return true;
        case SDL_SCANCODE_P: log_paused = !log_paused; return true;
        default: return false;
    }
}

// --shot out.bmp patch.orca ms [song|load|help|dream:N|scan|cell:D:R|pN] [dir]:
// render one frame to a file (used to check the screens without a person at the keyboard)
static int shot(int argc, char **argv, const char *dir) {
    uint32_t t = 1000;
    emu_init(dir, t);
    FILE *f = fopen(argv[3], "rb");
    if (f) {
        char buf[256];
        int y = 0;
        while (y < SF_H && fgets(buf, sizeof buf, f)) {
            for (int x = 0; x < SF_W && buf[x] && buf[x] != '\n' && buf[x] != '\r'; x++) sf_set(x, y, buf[x]);
            y++;
        }
        fclose(f);
    }
    if (!emu_playing()) emu_key(0x2C, 0, false);  // space: play (it usually already is)
    int ms = atoi(argv[4]);
    for (int i = 0; i < ms; i++) emu_tick(++t);
    if (argc > 5 && !strcmp(argv[5], "song")) emu_key(0x17, 0x01, false);  // ctrl-t
    if (argc > 5 && !strcmp(argv[5], "load")) emu_key(0x12, 0x01, false);  // ctrl-o
    if (argc > 5 && !strcmp(argv[5], "live")) emu_key(0x12, 0x04, false);  // alt-o back
    if (argc > 5 && !strcmp(argv[5], "help")) emu_key(0x0B, 0x04, false);  // alt-h
    if (argc > 5 && !strncmp(argv[5], "dream:", 6)) emu_set_idle(5 * 60 * 1000 + (uint32_t)atoi(argv[5] + 6));
    if (argc > 5 && !strcmp(argv[5], "scan")) emu_key(0x0C, 0x01, false);  // ctrl-i
    // cell: load P03, put the cursor on cells given as "cell:DOWN:RIGHT"
    if (argc > 5 && !strncmp(argv[5], "cell:", 5)) {
        int dn = atoi(argv[5] + 5), rt = atoi(strchr(argv[5] + 5, ':') + 1);
        emu_key(0x12, 0x01, false);
        emu_key(0x51, 0, false);
        emu_key(0x51, 0, false);
        emu_key(0x28, 0, false);
        for (int i = 0; i < 300; i++) emu_tick(++t);
        for (int i = 0; i < dn; i++) emu_key(0x51, 0, false);
        for (int i = 0; i < rt; i++) emu_key(0x4F, 0, false);
        for (int i = 0; i < 1600; i++) emu_tick(++t);  // past the LOADED message
    }
    if (argc > 5 && argv[5][0] == 'p' && argv[5][1]) {  // p2: load patch 2 and play
        emu_key(0x12, 0x01, false);
        for (int i = 1; i < atoi(argv[5] + 1); i++) emu_key(0x51, 0, false);
        emu_key(0x28, 0, false);
        for (int i = 0; i < ms; i++) emu_tick(++t);
    }
    if (argc > 5 && !strncmp(argv[5], "emuhelp:", 8)) {  // the emulator's help, page N
        snprintf(data_dir, sizeof data_dir, "%s", dir);
        char *base = SDL_GetBasePath();
        snprintf(res_dir, sizeof res_dir, "%s", base ? base : "");
        SDL_free(base);
        help_load();
        help_page = atoi(argv[5] + 8) % 4;
    }
    emu_tick(++t);
    emu_refresh();
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, WIN_W, WIN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    ren = SDL_CreateSoftwareRenderer(s);
    draw();
    int r = SDL_SaveBMP(s, argv[2]);
    if (r) fprintf(stderr, "can't write %s: %s\n", argv[2], SDL_GetError());
    else printf("shot %s\n", argv[2]);
    return r ? 1 : 0;
}

static void set_dirs(void) {
    char *base = SDL_GetBasePath();
    snprintf(res_dir, sizeof res_dir, "%s", base ? base : "");
    SDL_free(base);
    // ~/Library/Application Support/Orca Seaflake Teletype (the Mac app's folder),
    // %APPDATA%\Orca Seaflake Teletype, ~/.local/share/Orca Seaflake Teletype
    char *pref = SDL_GetPrefPath("", "Orca Seaflake Teletype");
    snprintf(data_dir, sizeof data_dir, "%s", pref ? pref : ".");
    SDL_free(pref);
    size_t n = strlen(data_dir);
    while (n > 1 && (data_dir[n - 1] == '/' || data_dir[n - 1] == '\\')) data_dir[--n] = 0;
}

int main(int argc, char **argv) {
    log_lock = SDL_CreateMutex();
    if (argc > 4 && !strcmp(argv[1], "--shot")) {
        // headless: no window, no MIDI, a throwaway scene folder
        if (SDL_Init(0) != 0) {
            fprintf(stderr, "SDL: %s\n", SDL_GetError());
            return 1;
        }
        emu_set_log(add_log);
        char tmp[1100];
        if (argc > 6) snprintf(tmp, sizeof tmp, "%s", argv[6]);
        else {
            const char *t = getenv("TMPDIR");
            if (!t) t = getenv("TEMP");
            snprintf(tmp, sizeof tmp, "%s" PATH_SEP "sf-shot", t ? t : ".");
        }
        int r = shot(argc, argv, tmp);
        SDL_Quit();
        return r;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    set_dirs();

    // --list-midi: the outputs, --midi-port NAME|NUMBER: use this one (and remember it)
    char choice[300];
    bool have_choice = setting_get("midi-port.txt", choice, sizeof choice);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--list-midi")) {
            int n = midi_port_count();
            for (int k = 0; k < n; k++) printf("%d: %s\n", k, midi_port_name(k));
            if (!n) printf("no MIDI outputs\n");
            SDL_Quit();
            return 0;
        }
        if (!strcmp(argv[i], "--midi-port") && i + 1 < argc) {
            snprintf(choice, sizeof choice, "%s", argv[++i]);
            have_choice = true;
        }
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Window *win = SDL_CreateWindow("Orca Seaflake TT", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WIN_W,
                                       WIN_H, SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE);
    if (!win) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_RenderSetLogicalSize(ren, WIN_W, WIN_H);

    midi_port_open(have_choice ? choice : NULL);
    find_flasher();
    if (fl_tool[0]) SDL_DetachThread(SDL_CreateThread(watch_thread, "dfu-watch", NULL));
    help_load();
    emu_set_log(add_log);
    emu_set_midi(midi_port_send);
    emu_init(data_dir, now_ms());
    add_log(3, "ORCA SEAFLAKE READY. SPACE PLAYS, ALT-H HELP, CTRL-O LOADS A PATCH, F12 H: THE EMULATOR'S KEYS.");
    add_log(3, midi_port_status());
    add_log(3, data_dir);

    bool run = true;
    uint32_t last_draw = 0;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) run = false;
            if (e.type == SDL_KEYDOWN) {
                SDL_Keymod km = e.key.keysym.mod;
                SDL_Scancode sc = e.key.keysym.scancode;
                if (help_page >= 0) {
                    help_key(sc, km);
                    continue;
                }
                // the flasher's confirmation takes the next key
                if (fl_state == FL_CONFIRM && !e.key.repeat) {
                    if (sc == SDL_SCANCODE_Y && fl_hex[0]) {
                        fl_state = FL_FLASHING;
                        SDL_DetachThread(SDL_CreateThread(flash_thread, "dfu-flash", NULL));
                    }
                    else {
                        fl_state = FL_FOUND;
                        add_log(3, "FLASH CANCELLED");
                    }
                    continue;
                }
                if (menu_open && !e.key.repeat) {
                    menu_open = false;
                    if (sc != SDL_SCANCODE_ESCAPE && sc != SDL_SCANCODE_F12) command(sc, &run);
                    continue;
                }
                if (sc == SDL_SCANCODE_F12) {
                    menu_open = true;
                    continue;
                }
                if (sc == SDL_SCANCODE_F11) {
                    if (!e.key.repeat) emu_front();
                    continue;
                }
                // cmd shortcuts belong to the emulator (Mac)
                if ((km & KMOD_GUI) && command(sc, &run)) continue;
                // SDL scancodes are USB HID usage codes, as the module receives
                if (sc < 0xE0) emu_key((uint8_t)sc, hid_mod(km), e.key.repeat != 0);
            }
            if (e.type == SDL_KEYUP && e.key.keysym.scancode < 0xE0 && help_page < 0)
                emu_key_release((uint8_t)e.key.keysym.scancode, hid_mod(e.key.keysym.mod));
        }
        emu_tick(now_ms());
        uint32_t t = now_ms();
        if (t - last_draw >= 16) {
            last_draw = t;
            emu_refresh();
            draw();
        }
        SDL_Delay(1);
    }
    midi_port_close();
    SDL_Quit();
    return 0;
}
