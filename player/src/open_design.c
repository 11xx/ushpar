#include "open_design.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ushpar/compiler.h>
#include <ushpar/package.h>

#include "presentation.h"

bool gw_output_conflict(const char *shot, const char *input) {
    struct stat a, b;
    return shot && input && !stat(shot, &a) && !stat(input, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

static bool compile(const char *source, size_t size, const usp_manifest *manifest, gw_program *program) {
    size_t count;
    const usp_signal *signals = gw_signals(&count);
    usp_error err = {0};
    if (!usp_compile(source, size, signals, count, program, NULL, &err) || !gw_validate(program, NULL, &err)) {
        if (err.where.line) {
            fprintf(stderr, "Line %u, column %u. ", err.where.line, err.where.column);
        }
        fprintf(stderr, "%s\n", err.message);
        return false;
    }
    if (manifest && !usp_manifest_equal(manifest, &program->manifest)) {
        fprintf(stderr, "Package manifest does not match the embedded design.\n");
        return false;
    }
    return true;
}

static bool load_package(const char *path, gw_program *program) {
    usp_package *package = NULL;
    usp_package_status status = usp_package_open(path, &package);
    if (status != USP_PACKAGE_OK) {
        fprintf(stderr, "%s\n", usp_package_message(status));
        return false;
    }
    const usp_package_view *view = usp_package_content(package);
    bool ok = compile(view->source, view->source_size, &view->manifest, program);
    usp_package_close(package);
    return ok;
}

static bool load_source(const char *path, gw_program *program) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        perror("Cannot open source");
        return false;
    }
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 1 || st.st_size > USP_PACKAGE_SOURCE_MAX) {
        fprintf(stderr, "Expected a nonempty regular source file up to %u bytes.\n", (unsigned)USP_PACKAGE_SOURCE_MAX);
        close(fd);
        return false;
    }
    FILE *file = fdopen(fd, "rb");
    if (!file) {
        perror("Cannot read source");
        close(fd);
        return false;
    }
    size_t size = (size_t)st.st_size;
    char *text = malloc(size);
    bool ok = text && fread(text, 1, size, file) == size && fgetc(file) == EOF && !ferror(file);
    if (fclose(file) || !ok) {
        fprintf(stderr, "Cannot read complete source.\n");
        free(text);
        return false;
    }
    ok = compile(text, size, NULL, program);
    free(text);
    return ok;
}

gw_program *gw_open_design(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext || (strcmp(ext, ".ush") && strcmp(ext, ".ushpack"))) {
        fprintf(stderr, "Expected a .ush or .ushpack file.\n");
        return NULL;
    }
    gw_program *program = malloc(sizeof *program);
    if (!program) {
        perror("Cannot allocate design");
        return NULL;
    }
    bool ok = !strcmp(ext, ".ush") ? load_source(path, program) : load_package(path, program);
    if (!ok) {
        free(program);
        return NULL;
    }
    return program;
}

static bool preview(const gw_view *view, const gw_frame *frame, const gw_program *next, usp_error *err) {
    double params[USP_PARAMS];
    gw_preserve_parameters(view, next, params);
    const usp_values *live = gw_evaluated(view);
    if (live) {
        usp_values result;
        return usp_evaluate(next, params, live->inputs, &result, err);
    }
    usp_evaluation evaluation = {0};
    return gw_update_values(next, gw_controls(view), frame, NULL, gw_time(view), gw_reduced(view), NULL, &evaluation,
                            params, err);
}

void gw_reload_design(gw_view *view, const gw_frame *frame, const char *path) {
    gw_program *next = gw_open_design(path);
    if (!next) {
        return;
    }
    usp_error err = {0};
    if (preview(view, frame, next, &err) && gw_activate(view, next, &err)) {
        fprintf(stderr, "Loaded %s\n", next->manifest.title);
    } else {
        fprintf(stderr, "Reload failed. %s\n", err.message);
    }
    free(next);
}
