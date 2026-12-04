#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>

typedef enum {
    OK = 0,
    ERR_ARGS,
    ERR_NULL,
    ERR_EMPTY_SUBSTR,
    ERR_MEMORY,
    ERR_OPEN,
    ERR_READ,
    ERR_WRITE
} Status;

static const char *status_msg(Status s) {
    switch (s) {
        case OK:               return "success";
        case ERR_ARGS:         return "invalid arguments";
        case ERR_NULL:         return "null pointer or empty path";
        case ERR_EMPTY_SUBSTR: return "empty substring";
        case ERR_MEMORY:       return "memory allocation failed";
        case ERR_OPEN:         return "cannot open file";
        case ERR_READ:         return "file read error";
        case ERR_WRITE:        return "file write error";
        default:               return "unknown error";
    }
}

typedef struct {
    size_t line;
    size_t col;
} Match;

static Status load_file(const char *path, char **out_buf, size_t *out_len) {
    if (path == NULL || out_buf == NULL || out_len == NULL) return ERR_NULL;
    *out_buf = NULL;
    *out_len = 0;

    FILE *f = fopen(path, "rb");
    if (f == NULL) return ERR_OPEN;

    size_t cap = 1024, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL) { fclose(f); return ERR_MEMORY; }

    int c;
    while ((c = fgetc(f)) != EOF) {
        if (len + 1 >= cap) {
            if (cap > SIZE_MAX / 2) { free(buf); fclose(f); return ERR_MEMORY; }
            char *tmp = realloc(buf, cap * 2);
            if (tmp == NULL) { free(buf); fclose(f); return ERR_MEMORY; }
            buf = tmp;
            cap *= 2;
        }
        buf[len++] = (char)c;
    }
    if (ferror(f)) { free(buf); fclose(f); return ERR_READ; }
    if (fclose(f) != 0) { free(buf); return ERR_READ; }

    buf[len] = '\0';
    *out_buf = buf;
    *out_len = len;
    return OK;
}

static Status find_occurrences(const char *text, size_t text_len, const char *pat, size_t pat_len, Match **out_matches, size_t *out_count) {
    if (text == NULL || pat == NULL || out_matches == NULL || out_count == NULL) return ERR_NULL;
    *out_matches = NULL;
    *out_count = 0;
    if (pat_len == 0) return ERR_EMPTY_SUBSTR;
    if (text_len < pat_len) return OK;

    size_t last[256];
    for (int i = 0; i < 256; i++) last[i] = pat_len;
    for (size_t i = 0; i < pat_len; i++) last[(unsigned char)pat[i]] = i;

    size_t cap = 8, count = 0;
    Match *matches = malloc(cap * sizeof *matches);
    if (matches == NULL) return ERR_MEMORY;

    size_t line = 1, line_start = 0, scanned = 0;
    size_t i = 0;
    while (i <= text_len - pat_len) {
        size_t j = pat_len;
        while (j > 0 && text[i + j - 1] == pat[j - 1]) j--;

        if (j == 0) {
            if (count == cap) {
                if (cap > SIZE_MAX / sizeof *matches / 2) { free(matches); return ERR_MEMORY; }
                Match *tmp = realloc(matches, cap * 2 * sizeof *matches);
                if (tmp == NULL) { free(matches); return ERR_MEMORY; }
                matches = tmp;
                cap *= 2;
            }
            while (scanned < i) {
                if (text[scanned] == '\n') { line++; line_start = scanned + 1; }
                scanned++;
            }
            matches[count].line = line;
            matches[count].col = i - line_start + 1;
            count++;
            i += 1;
        } else {
            size_t p = j - 1;
            size_t k = last[(unsigned char)text[i + p]];
            size_t shift;
            if (k == pat_len) shift = p + 1;
            else if (k < p) shift = p - k;
            else shift = 1;
            i += shift;
        }
    }

    *out_matches = matches;
    *out_count = count;
    return OK;
}

static Status search_in_file(const char *path, const char *substr, size_t substr_len,
                             Match **out_matches, size_t *out_count) {
    if (path == NULL || substr == NULL || out_matches == NULL || out_count == NULL) return ERR_NULL;
    *out_matches = NULL;
    *out_count = 0;

    char *buf = NULL;
    size_t len = 0;
    Status st = load_file(path, &buf, &len);
    if (st != OK) return st;

    st = find_occurrences(buf, len, substr, substr_len, out_matches, out_count);
    free(buf);
    return st;
}

Status search_in_files(const char *substr, int nfiles, size_t *out_total,
                       size_t *out_counts, Match **out_matches, ...) {
    if (substr == NULL || out_total == NULL || out_counts == NULL || out_matches == NULL) return ERR_NULL;
    if (nfiles < 0) return ERR_ARGS;
    if (substr[0] == '\0') return ERR_EMPTY_SUBSTR;

    size_t substr_len = strlen(substr);
    *out_total = 0;
    for (int i = 0; i < nfiles; i++) { out_matches[i] = NULL; out_counts[i] = 0; }

    va_list ap;
    va_start(ap, out_matches);
    Status st = OK;
    size_t total = 0;
    for (int i = 0; i < nfiles; i++) {
        const char *path = va_arg(ap, const char *);
        if (path == NULL || path[0] == '\0') { st = ERR_NULL; break; }
        st = search_in_file(path, substr, substr_len, &out_matches[i], &out_counts[i]);
        if (st != OK) break;
        total += out_counts[i];
    }
    va_end(ap);

    if (st != OK) {
        for (int i = 0; i < nfiles; i++) {
            free(out_matches[i]);
            out_matches[i] = NULL;
            out_counts[i] = 0;
        }
        return st;
    }
    *out_total = total;
    return OK;
}

int main(int argc, char *argv[]) {
    if (argc != 1) {
        fprintf(stderr, "Usage: %s\n", argv[0]);
        return ERR_ARGS;
    }

    const char *substr = "aa";
    const char *paths[3] = {"f1.txt", "f2.txt", "f3.txt"};

    Match *matches[3] = {NULL, NULL, NULL};
    size_t counts[3] = {0, 0, 0};
    size_t total = 0;

    Status st = search_in_files(substr, 3, &total, counts, matches, paths[0], paths[1], paths[2]);
    if (st != OK) {
        fprintf(stderr, "Error: %s\n", status_msg(st));
    } else {
        printf("Total occurrences: %zu\n", total);
        for (int i = 0; i < 3; i++) {
            printf("\t%s: %zu\n", paths[i], counts[i]);
            for (size_t j = 0; j < counts[i]; j++)
                printf("\t\tline %zu, symbol %zu\n", matches[i][j].line, matches[i][j].col);
        }
    }

    for (int i = 0; i < 3; i++) free(matches[i]);
    if (st == OK && fflush(stdout) != 0) st = ERR_WRITE;
    return st;
}