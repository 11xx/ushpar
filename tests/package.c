#define _POSIX_C_SOURCE 200809L
#include <ushpar/package.h>

#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char source[] = "# Café ☕\r\nscale = 1.0 + sin(t)\n";
static const unsigned char pixel[] = {0, 255, 30, 10};
static const usp_package_view fixture = {
    .manifest =
        {
            .schema = USP_PACKAGE_SCHEMA,
            .version = 1,
            .id = "sleeve",
            .title = "Suíte ✨",
            .surface = "player",
            .required_count = 1,
            .required = {"text"},
            .preferred_count = 1,
            .preferred = {"material_soft_blur"},
        },
    .source = source,
    .source_size = sizeof source - 1,
    .resource_count = 1,
    .resources = {{
        .name = "grain",
        .width = 1,
        .height = 1,
        .rgba = pixel,
        .size = sizeof pixel,
    }},
};

static usp_package *pack(const usp_package_view *v) {
    usp_package *p = NULL;
    assert(usp_package_pack(v, &p) == USP_PACKAGE_OK);
    return p;
}

static bool same(const usp_package *a, const usp_package *b) {
    size_t as, bs;
    const unsigned char *ab = usp_package_bytes(a, &as);
    const unsigned char *bb = usp_package_bytes(b, &bs);
    return as == bs && !memcmp(ab, bb, as);
}

static void schema_vector(void) {
    static const unsigned char expected[] = "USHPACK\n\1\0\0\0\1\0\0\0a\0A\0player\0"
                                            "\0\0\0\0\0\0\0\0\1\0\0\0x\0\0\0\0\0\x0f\x9f\xcf\x7b";
    usp_package_view v = {
        .manifest = {.schema = 1, .version = 1, .id = "a", .title = "A", .surface = "player"},
        .source = "x",
        .source_size = 1,
    };
    usp_package *p = pack(&v);
    size_t size;
    const unsigned char *bytes = usp_package_bytes(p, &size);
    assert(size == sizeof expected - 1 && !memcmp(bytes, expected, size));
    usp_package_close(p);
}

static void roundtrip(void) {
    usp_package *p = pack(&fixture);
    size_t size;
    const unsigned char *bytes = usp_package_bytes(p, &size);
    usp_package *copy = NULL;
    assert(usp_package_unpack(bytes, size, &copy) == USP_PACKAGE_OK);
    usp_package_close(p);
    const usp_package_view *v = usp_package_content(copy);
    assert(v->source_size == sizeof source - 1 && !memcmp(v->source, source, sizeof source));
    assert(usp_manifest_equal(&v->manifest, &fixture.manifest));
    usp_manifest other = v->manifest;
    other.required[1][1] = 'x';
    assert(usp_manifest_equal(&v->manifest, &other));
    other.required[0][0] = 's';
    assert(!usp_manifest_equal(&v->manifest, &other));
    other = v->manifest;
    other.preferred_count = 0;
    assert(!usp_manifest_equal(&v->manifest, &other));
    other = v->manifest;
    other.title[0] = 'T';
    assert(!usp_manifest_equal(&v->manifest, &other));
    assert(!strcmp(v->manifest.preferred[0], "material_soft_blur"));
    assert(v->resource_count == 1 && !memcmp(v->resources[0].rgba, pixel, sizeof pixel));
    p = pack(v);
    assert(same(p, copy));
    usp_package *out = copy;
    bytes = usp_package_bytes(p, &size);
    unsigned char *damaged = malloc(size);
    assert(damaged);
    memcpy(damaged, bytes, size);
    for (size_t i = 0; i < size; ++i) {
        assert(usp_package_unpack(bytes, i, &out) == USP_PACKAGE_CORRUPT);
        damaged[i] ^= 1;
        assert(usp_package_unpack(damaged, size, &out) == USP_PACKAGE_CORRUPT);
        damaged[i] ^= 1;
        assert(out == copy);
    }
    assert(usp_package_unpack(bytes, USP_PACKAGE_SIZE_MAX + 1, &out) == USP_PACKAGE_LIMIT);
    free(damaged);
    usp_package_close(copy);
    usp_package_close(p);
}

static void refresh_crc(unsigned char *bytes, size_t size) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size - 4; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        bytes[size - 4 + i] = (unsigned char)((~crc >> (i * 8)) & 255);
    }
}

static void malformed_frames(void) {
    usp_package *p = pack(&fixture);
    size_t size;
    const unsigned char *bytes = usp_package_bytes(p, &size);
    unsigned char *data = malloc(size + 1);
    assert(data);
    usp_package *out = NULL;
    for (size_t i = 12; i < size; ++i) {
        memcpy(data, bytes, i);
        refresh_crc(data, i);
        assert(usp_package_unpack(data, i, &out) != USP_PACKAGE_OK);
    }
    memcpy(data, bytes, size);
    refresh_crc(data, size + 1);
    assert(usp_package_unpack(data, size + 1, &out) == USP_PACKAGE_CORRUPT);
    memcpy(data, bytes, size);
    data[8] = 2;
    refresh_crc(data, size);
    assert(usp_package_unpack(data, size, &out) == USP_PACKAGE_SCHEMA_ERROR);
    memcpy(data, bytes, size);
    data[16] = '/';
    refresh_crc(data, size);
    assert(usp_package_unpack(data, size, &out) == USP_PACKAGE_INVALID);
    memcpy(data, bytes, size);
    memset(data + size - 4 - sizeof pixel - 8, 255, 8);
    refresh_crc(data, size);
    assert(usp_package_unpack(data, size, &out) == USP_PACKAGE_LIMIT);
    assert(!out);
    free(data);
    usp_package_close(p);
}

static void invalid_input(void) {
    usp_package *out = NULL;
    usp_package_view v = fixture;
    v.manifest.version = 0;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v.manifest.schema++;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_SCHEMA_ERROR);
    v = fixture;
    v.manifest.required_count = SIZE_MAX;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_LIMIT);
    v = fixture;
    memcpy(v.manifest.preferred[0], "text", 5);
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v = fixture;
    memset(v.manifest.id, 'a', sizeof v.manifest.id);
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v = fixture;
    memcpy(v.manifest.id, "../x", 5);
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v = fixture;
    v.manifest.title[1] = '\n';
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v = fixture;
    memcpy(v.resources[0].name, "a/b", 4);
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v = fixture;
    v.resources[0].size--;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v.resources[0].width = UINT32_MAX;
    v.resources[0].height = UINT32_MAX;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_LIMIT);
    v = fixture;
    v.resources[1] = v.resources[0];
    v.resource_count++;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    v = fixture;
    const char *invalid[] = {
        "",         "\xc0\x80", "\xc2\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf0\x83\x81\x81",
        "\xe2\x80", "\x7f",     "a\x81"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        v.source = invalid[i];
        v.source_size = strlen(v.source);
        assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    }
    v.source = "x\0y";
    v.source_size = 3;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_INVALID);
    assert(!out);
}

static void max_size(void) {
    char *text = malloc(USP_PACKAGE_SOURCE_MAX);
    unsigned char *rgba = calloc(USP_PACKAGE_PIXELS_MAX, 4);
    assert(text && rgba);
    memset(text, 'a', USP_PACKAGE_SOURCE_MAX);
    usp_package_view v = fixture;
    v.source = text;
    v.source_size = USP_PACKAGE_SOURCE_MAX;
    v.resource_count = USP_PACKAGE_RESOURCE_MAX;
    for (size_t i = 0; i < v.resource_count; ++i) {
        v.resources[i] = (usp_package_resource){
            .width = 256,
            .height = 256,
            .size = USP_PACKAGE_PIXELS_MAX * 4,
            .rgba = rgba,
        };
        v.resources[i].name[0] = (char)('a' + i);
    }
    usp_package *p = pack(&v);
    free(text);
    free(rgba);
    assert(strlen(usp_package_content(p)->source) == USP_PACKAGE_SOURCE_MAX);
    usp_package *q = pack(usp_package_content(p));
    assert(same(p, q));
    v = *usp_package_content(p);
    v.source_size++;
    usp_package *out = NULL;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_LIMIT);
    v = *usp_package_content(p);
    v.resource_count++;
    assert(usp_package_pack(&v, &out) == USP_PACKAGE_LIMIT);
    usp_package_close(q);
    usp_package_close(p);
}

static bool validate(const usp_package_view *view, void *context) {
    return !context && !strcmp(view->manifest.surface, "player") && view->manifest.required_count == 1 &&
           !strcmp(view->manifest.required[0], "text") && !strcmp(view->source, source);
}

static void readback(const char *path, const usp_package *expected) {
    usp_package *p = NULL;
    assert(usp_package_open(path, &p) == USP_PACKAGE_OK);
    assert(same(p, expected));
    usp_package_close(p);
}

static void interrupted_write(const usp_package *before, const usp_package *after, bool interrupted) {
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        struct rlimit limit = {.rlim_cur = 20, .rlim_max = 20};
        struct rlimit no_core = {0};
        assert(!setrlimit(RLIMIT_CORE, &no_core));
        assert(!setrlimit(RLIMIT_FSIZE, &limit));
        assert(signal(SIGXFSZ, interrupted ? SIG_DFL : SIG_IGN) != SIG_ERR);
        usp_package_status status = usp_package_install("profile", after, before, validate, NULL);
        _exit(status == USP_PACKAGE_IO ? 0 : 1);
    }
    int result;
    assert(waitpid(child, &result, 0) == child);
    if (interrupted) {
        assert(WIFSIGNALED(result) && WTERMSIG(result) == SIGXFSZ);
    } else {
        assert(WIFEXITED(result) && WEXITSTATUS(result) == 0);
    }
    readback("profile/sleeve.ushpack", before);
}

static void competing_editors(const usp_package *base) {
    usp_package_view v = fixture;
    v.manifest.version = 3;
    usp_package *a = pack(&v);
    v.manifest.version = 4;
    usp_package *b = pack(&v);
    assert(usp_package_export("race.ushpack", base, NULL, validate, NULL) == USP_PACKAGE_OK);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        usp_package_status status = usp_package_export("race.ushpack", a, base, validate, NULL);
        _exit(status == USP_PACKAGE_OK ? 0 : (status == USP_PACKAGE_CONFLICT ? 1 : 2));
    }
    usp_package_status status = usp_package_export("race.ushpack", b, base, validate, NULL);
    int result;
    assert(waitpid(child, &result, 0) == child && WIFEXITED(result));
    if (WEXITSTATUS(result) == 0) {
        assert(status == USP_PACKAGE_CONFLICT);
        readback("race.ushpack", a);
    } else {
        assert(WEXITSTATUS(result) == 1 && status == USP_PACKAGE_OK);
        readback("race.ushpack", b);
    }
    assert(!unlink("race.ushpack"));
    usp_package_close(a);
    usp_package_close(b);
}

static void transactions(void) {
    usp_package *p = pack(&fixture);
    usp_package_view v = fixture;
    v.manifest.version++;
    usp_package *q = pack(&v);
    assert(usp_package_install("missing", p, NULL, validate, &v) == USP_PACKAGE_REJECTED);
    assert(usp_package_install("missing", p, NULL, validate, NULL) == USP_PACKAGE_MISSING);
    assert(usp_package_install("profile", p, NULL, NULL, NULL) == USP_PACKAGE_INVALID);
    assert(usp_package_install("profile", p, NULL, validate, NULL) == USP_PACKAGE_OK);
    assert(usp_package_install("profile", q, NULL, validate, NULL) == USP_PACKAGE_CONFLICT);
    assert(usp_package_install("profile", q, p, validate, &v) == USP_PACKAGE_REJECTED);
    competing_editors(p);
    interrupted_write(p, q, false);
    interrupted_write(p, q, true);
    assert(usp_package_install("profile", q, p, validate, NULL) == USP_PACKAGE_OK);
    assert(usp_package_install("profile", p, p, validate, NULL) == USP_PACKAGE_CONFLICT);
    readback("profile/sleeve.ushpack", q);
    assert(usp_package_export("sample.ushpack", p, NULL, validate, NULL) == USP_PACKAGE_OK);
    assert(usp_package_export("./sample.ushpack", q, NULL, validate, NULL) == USP_PACKAGE_CONFLICT);
    assert(usp_package_export("sample.ushpack", q, p, validate, &v) == USP_PACKAGE_REJECTED);
    readback("sample.ushpack", p);
    assert(usp_package_export("./sample.ushpack", q, p, validate, NULL) == USP_PACKAGE_OK);
    memcpy(v.manifest.id, "aurora", 7);
    usp_package *other = pack(&v);
    assert(usp_package_export("./sample.ushpack", other, q, validate, NULL) == USP_PACKAGE_CONFLICT);
    readback("sample.ushpack", q);
    assert(usp_package_install("profile", other, NULL, validate, NULL) == USP_PACKAGE_OK);
    usp_package_close(other);
    usp_package_close(q);
    usp_package_close(p);
}

static void catalog_cases(void) {
    usp_catalog *catalog = malloc(sizeof *catalog);
    assert(catalog);
    assert(usp_catalog_scan("profile", catalog) == USP_PACKAGE_OK);
    assert(catalog->count == 2);
    assert(!strcmp(catalog->entries[0].manifest.id, "aurora"));
    assert(!strcmp(catalog->entries[1].manifest.id, "sleeve"));
    assert(catalog->entries[1].manifest.version == 2);
    assert(!symlink("../sample.ushpack", "profile/link.ushpack"));
    assert(!mkfifo("profile/pipe.ushpack", 0600));
    assert(!link("sample.ushpack", "profile/copy.ushpack"));
    int fd = open("profile/truncated.ushpack", O_CREAT | O_EXCL | O_WRONLY, 0600);
    assert(fd >= 0 && write(fd, "test", 4) == 4 && !close(fd));
    assert(usp_catalog_scan("profile", catalog) == USP_PACKAGE_OK);
    assert(catalog->count == 6);
    assert(catalog->entries[0].status == USP_PACKAGE_INVALID);
    assert(catalog->entries[1].status == USP_PACKAGE_INVALID);
    assert(catalog->entries[2].status == USP_PACKAGE_CORRUPT);
    assert(catalog->entries[3].status == USP_PACKAGE_OK);
    assert(catalog->entries[4].status == USP_PACKAGE_DUPLICATE);
    assert(catalog->entries[5].status == USP_PACKAGE_DUPLICATE);
    usp_package *p = pack(&fixture);
    assert(usp_package_install("profile", p, NULL, validate, NULL) == USP_PACKAGE_DUPLICATE);
    assert(!unlink("profile/sleeve.ushpack"));
    assert(usp_catalog_scan("profile", catalog) == USP_PACKAGE_OK);
    assert(catalog->entries[4].status == USP_PACKAGE_MISNAMED);
    assert(usp_package_install("profile", p, NULL, validate, NULL) == USP_PACKAGE_DUPLICATE);
    assert(!unlink("profile/copy.ushpack"));
    assert(!symlink("../sample.ushpack", "profile/sleeve.ushpack"));
    assert(usp_package_install("profile", p, NULL, validate, NULL) == USP_PACKAGE_CONFLICT);
    assert(usp_package_export("profile/truncated.ushpack", p, p, validate, NULL) == USP_PACKAGE_CONFLICT);
    assert(usp_catalog_scan("missing", catalog) == USP_PACKAGE_MISSING && catalog->count == 5);
    for (size_t i = 0; i < USP_CATALOG_MAX; ++i) {
        char name[64];
        int n = snprintf(name, sizeof name, "profile/q%zu.ushpack", i);
        assert(n > 0 && (size_t)n < sizeof name);
        fd = open(name, O_CREAT | O_EXCL | O_WRONLY, 0600);
        assert(fd >= 0 && !close(fd));
    }
    assert(usp_catalog_scan("profile", catalog) == USP_PACKAGE_LIMIT && catalog->count == 5);
    assert(usp_package_install("profile", p, NULL, validate, NULL) == USP_PACKAGE_LIMIT);
    usp_package_close(p);
    free(catalog);
}

static void cleanup(void) {
    DIR *profile = opendir("profile");
    assert(profile);
    const struct dirent *entry;
    while ((entry = readdir(profile)) != NULL) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..")) {
            assert(!unlinkat(dirfd(profile), entry->d_name, 0));
        }
    }
    assert(!closedir(profile));
    assert(!rmdir("profile"));
    assert(!unlink("sample.ushpack"));
}

int main(void) {
    schema_vector();
    roundtrip();
    malformed_frames();
    invalid_input();
    max_size();
    const char *root = getenv("TMPDIR");
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/ushpack-XXXXXX", root && *root ? root : ".");
    assert(n > 0 && (size_t)n < sizeof path);
    int original = open(".", O_RDONLY | O_DIRECTORY);
    assert(original >= 0 && mkdtemp(path) && !chdir(path) && !mkdir("profile", 0700));
    transactions();
    catalog_cases();
    cleanup();
    assert(!fchdir(original) && !close(original) && !rmdir(path));
    puts("package tests passed");
    return 0;
}
