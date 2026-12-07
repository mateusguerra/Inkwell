/* Files: lightweight browser for the Kindle userstore. Books and manga open
 * in the existing MuPDF reader; directories are browsed in place. */
#include "ui.h"
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#define ROOT "/mnt/us"
#define MAX_FILES 400
#define LIST_Y 188
#define ROW_H 116

typedef struct { char name[256], path[512], detail[64]; int dir; } file_entry;
static file_entry entries[MAX_FILES];
static int nfiles, top;
static char current[512] = ROOT;
static rect up_btn, prev_btn, next_btn;

static int entry_cmp(const void *a, const void *b) {
    const file_entry *x = a, *y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
    return strcasecmp(x->name, y->name);
}

static void scan_dir(void) {
    nfiles = 0;
    DIR *d = opendir(current);
    struct dirent *de;
    while (d && (de = readdir(d)) && nfiles < MAX_FILES) {
        if (de->d_name[0] == '.') continue;
        file_entry *e = &entries[nfiles];
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", de->d_name);
        snprintf(e->path, sizeof e->path, "%s/%s", current, de->d_name);
        struct stat st;
        if (stat(e->path, &st)) continue;
        e->dir = S_ISDIR(st.st_mode);
        if (e->dir) snprintf(e->detail, sizeof e->detail, "Folder");
        else if (st.st_size < 1024 * 1024) snprintf(e->detail, sizeof e->detail, "%lld KB", (long long)st.st_size / 1024);
        else snprintf(e->detail, sizeof e->detail, "%lld MB", (long long)st.st_size / (1024 * 1024));
        nfiles++;
    }
    if (d) closedir(d);
    qsort(entries, nfiles, sizeof entries[0], entry_cmp);
}

static int readable_document(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    static const char *ext[] = {".pdf", ".epub", ".txt", ".mobi", ".fb2", ".cbz", ".cbt", ".xps"};
    for (int i = 0; i < 8; i++) if (!strcasecmp(dot, ext[i])) return 1;
    return 0;
}

static void draw_list(void) {
    char title[220], fit[240];
    snprintf(title, sizeof title, "Files");
    header(title);
    text_fit(&f_ui, 28, current, W - 2 * MARGIN - 190, fit, sizeof fit);
    text(&f_ui, 28, MARGIN, 160, fit, 0x50);
    up_btn = (rect){W - MARGIN - 190, 145, 190, 72};
    pill(up_btn, "Up", 0);
    int per = (H - LIST_Y - 142) / ROW_H;
    if (nfiles == 0) text(&f_ui, 34, MARGIN, LIST_Y + 32, "This folder is empty.", 0x60);
    for (int i = top; i < nfiles && i < top + per; i++) {
        int y = LIST_Y + (i - top) * ROW_H;
        text_fit(entries[i].dir ? &f_ui_bold : &f_ui, 34, entries[i].name, W - 2 * MARGIN - 220, fit, sizeof fit);
        text(entries[i].dir ? &f_ui_bold : &f_ui, 34, MARGIN + 8, y + 20, fit, BLACK);
        text_right(&f_ui, 26, W - MARGIN - 8, y + 26, entries[i].detail, 0x60);
        fill(MARGIN, y + ROW_H - 2, W - 2 * MARGIN, 1, 0xB0);
    }
    prev_btn = (rect){MARGIN, H - 118, 210, 84};
    next_btn = (rect){W - MARGIN - 210, H - 118, 210, 84};
    if (top > 0) pill(prev_btn, "Previous", 0);
    if (top + per < nfiles) pill(next_btn, "Next", 0);
    if (nfiles > per) {
        char pages[32];
        snprintf(pages, sizeof pages, "%d / %d", top / per + 1, (nfiles + per - 1) / per);
        text_center(&f_ui, 28, W / 2, H - 90, pages, 0x50);
    }
    flip();
}

static int open_reader(const char *path) {
    int st = 0;
    wait_last_update();
    pid_t pid = fork();
    if (pid == 0) { setsid(); execl("/usr/local/bin/books", "books", path, (char *)0); _exit(127); }
    if (pid > 0) waitpid(pid, &st, 0);
    input_drain(); screen_taken_back();
    return WIFEXITED(st) ? WEXITSTATUS(st) : 0;
}

int main(void) {
    if (fb_open() || fonts_load()) return 1;
    input_open();
    for (;;) {
        scan_dir();
        draw_list();
        int per = (H - LIST_Y - 142) / ROW_H;
        for (;;) {
            event e = input_wait(-1);
            if (e.type == EV_POWER) { sleep_now(); draw_list(); continue; }
            if (e.type == EV_DOWN) {
                if (hit(back_btn, e.x, e.y)) press_on(back_btn);
                else if (hit(up_btn, e.x, e.y)) press_on(up_btn);
                else if (top > 0 && hit(prev_btn, e.x, e.y)) press_on(prev_btn);
                else if (top + per < nfiles && hit(next_btn, e.x, e.y)) press_on(next_btn);
                else if (e.y >= LIST_Y && e.y < LIST_Y + per * ROW_H) press_on((rect){0, LIST_Y + ((e.y - LIST_Y) / ROW_H) * ROW_H, W, ROW_H});
                continue;
            }
            if (e.type != EV_TAP) continue;
            press_forget();
            if (hit(back_btn, e.x, e.y)) return 0;
            if (hit(up_btn, e.x, e.y)) {
                if (strcmp(current, ROOT)) {
                    char *slash = strrchr(current, '/');
                    if (slash && slash > current + strlen(ROOT)) *slash = 0;
                    else snprintf(current, sizeof current, "%s", ROOT);
                    top = 0;
                }
                break;
            }
            if (top > 0 && hit(prev_btn, e.x, e.y)) { top -= per; break; }
            if (top + per < nfiles && hit(next_btn, e.x, e.y)) { top += per; break; }
            if (e.y >= LIST_Y && e.y < LIST_Y + per * ROW_H) {
                int i = top + (e.y - LIST_Y) / ROW_H;
                if (i < nfiles) {
                    if (entries[i].dir) { snprintf(current, sizeof current, "%s", entries[i].path); top = 0; }
                    else if (readable_document(entries[i].name)) open_reader(entries[i].path);
                    else toast("No reader is available for this file type.");
                    break;
                }
            }
            press_off();
        }
    }
}
