/* writer.h: shared storage, word-count, and document-management primitives
 * for the future Inkwell Writerdeck editor (Markdown, plain text, journals).
 * Uses atomic saves from ui.h and hardware/on-screen keyboard events from eink.h. */
#ifndef WRITER_H
#define WRITER_H
#include "ui.h"
#include <ctype.h>
#include <sys/stat.h>
#include <time.h>

#define WRITER_DIR "/mnt/us/writing"
#define WRITER_JOURNAL_DIR "/mnt/us/writing/journal"

static inline void writer_ensure_dirs(void) {
    mkdir(WRITER_DIR, 0755);
    mkdir(WRITER_JOURNAL_DIR, 0755);
}

static inline int writer_is_doc_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    return !strcasecmp(dot, ".md") || !strcasecmp(dot, ".markdown") || !strcasecmp(dot, ".txt");
}

static inline int writer_word_count(const char *buf, int len) {
    int words = 0, in_word = 0;
    for (int i = 0; i < len && buf[i]; i++) {
        if (isspace((unsigned char)buf[i])) in_word = 0;
        else if (!in_word) { in_word = 1; words++; }
    }
    return words;
}

static inline void writer_journal_path(char *out, int n, time_t when) {
    struct tm *tm = localtime(&when);
    char date[32];
    strftime(date, sizeof date, "%Y-%m-%d", tm);
    snprintf(out, n, WRITER_JOURNAL_DIR "/%s.md", date);
}

#endif
