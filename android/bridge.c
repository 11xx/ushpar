#include "org_ushpar_demo_Native.h"

#include <assert.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/native_window_jni.h>
#endif

#include "art.h"
#include "demo.h"
#include "gw_program.h"
#include "offscreen.h"

#define JNI(name) Java_org_ushpar_demo_Native_##name
#define CHECK_ACTION(name) static_assert(GW_##name == org_ushpar_demo_Native_##name, "action ABI")

CHECK_ACTION(EXIT);
CHECK_ACTION(SWITCH);
CHECK_ACTION(MOTION);
CHECK_ACTION(QUEUE);
CHECK_ACTION(VOLUME);
CHECK_ACTION(LIKE);
CHECK_ACTION(SHUFFLE);
CHECK_ACTION(PREVIOUS);
CHECK_ACTION(TOGGLE);
CHECK_ACTION(FORWARD);
CHECK_ACTION(REPEAT);
CHECK_ACTION(SEEK);
CHECK_ACTION(PLAY);
CHECK_ACTION(MOVE);
CHECK_ACTION(ADJUST);
CHECK_ACTION(GLASS);
CHECK_ACTION(GROOVE);
CHECK_ACTION(AURORA);
static_assert(GW_TRACKS == 6 && GW_NEXT == 5, "queue and atlas shape");
static_assert(DEMO_STATE_SIZE == org_ushpar_demo_Native_STATE_SIZE, "state ABI");

typedef struct painter {
    demo snapshot;
    usp_palette palette;
    uint64_t palette_revision;
    gw_art *art;
    demo_gpu *gpu;
    int width, height;
    bool software, direct, automatic;
    atomic_bool cancelled;
} painter;

JNIEXPORT jlong JNICALL JNI(open)(JNIEnv *env, jclass type, jdoubleArray saved) {
    (void)type;
    demo *d = malloc(sizeof *d);
    if (d) {
        demo_init(d);
        jsize count = saved ? (*env)->GetArrayLength(env, saved) : 0;
        if (count == DEMO_STATE_SIZE || count == DEMO_TRANSPORT_SIZE) {
            double state[DEMO_STATE_SIZE];
            demo_save(d, state);
            (*env)->GetDoubleArrayRegion(env, saved, 0, count, state);
            demo_restore(d, state);
        }
    }
    return (jlong)(intptr_t)d;
}

JNIEXPORT void JNICALL JNI(close)(JNIEnv *env, jclass type, jlong handle) {
    (void)env;
    (void)type;
    free((demo *)(intptr_t)handle);
}

JNIEXPORT void JNICALL JNI(save)(JNIEnv *env, jclass type, jlong handle, jdoubleArray out) {
    (void)type;
    double state[DEMO_STATE_SIZE];
    demo_save((demo *)(intptr_t)handle, state);
    (*env)->SetDoubleArrayRegion(env, out, 0, DEMO_STATE_SIZE, state);
}

typedef struct binder {
    JNIEnv *env;
    jobject view;
    jmethodID method;
} binder;

static void place(binder b, int role, int slot, const char *name, gw_box rect) {
    JNIEnv *env = b.env;
    if ((*env)->ExceptionCheck(env)) {
        return;
    }
    jstring label = name ? (*env)->NewStringUTF(env, name) : NULL;
    if (name && !label) {
        return;
    }
    (*env)->CallVoidMethod(env, b.view, b.method, role, slot, label, rect.x, rect.y, rect.w, rect.h);
    if (label) {
        (*env)->DeleteLocalRef(env, label);
    }
}

JNIEXPORT void JNICALL JNI(layout)(JNIEnv *env, jclass type, jlong handle, jint w, jint h, jfloat density,
                                   jboolean reduced, jobject view) {
    (void)type;
    demo *d = (demo *)(intptr_t)handle;
    demo_layout(d, w, h, density, reduced);
    const gw_layout *l = &d->layout;
    jclass cls = (*env)->GetObjectClass(env, view);
    if (!cls) {
        return;
    }
    binder b = {
        .env = env,
        .view = view,
        .method = (*env)->GetMethodID(env, cls, "place", "(IILjava/lang/String;FFFF)V"),
    };
    if (!b.method) {
        return;
    }
    const gw_track *t = d->frame.tracks;
    place(b, org_ushpar_demo_Native_HERO, d->frame.liked, t->title, l->hero);
    place(b, org_ushpar_demo_Native_BYLINE, 0, t->artist, l->byline);
    place(b, org_ushpar_demo_Native_ARTWORK, l->cover_turn != 0, t->album, l->artwork);
    place(b, org_ushpar_demo_Native_VOLUME_RAIL, 0, NULL, l->volume);
    place(b, org_ushpar_demo_Native_TRACK, (int)d->frame.duration, NULL, l->track);
    place(b, org_ushpar_demo_Native_DIAL, l->portrait, NULL, l->dial);
    place(b, org_ushpar_demo_Native_FOOTER, l->visible, NULL, l->footer);
    for (int i = 0; i < GW_NEXT; i++) {
        place(b, org_ushpar_demo_Native_COVER, i + 1, t[i + 1].title, l->covers[i]);
    }
    for (int i = 0; i < l->n; i++) {
        const gw_control *c = l->control + i;
        if (c->action != GW_ADJUST || c->enabled) {
            place(b, (int)c->action, c->slot, c->name, c->rect);
        }
    }
}

JNIEXPORT jint JNICALL JNI(touch)(JNIEnv *env, jclass type, jlong handle, jint kind, jint id, jfloat x, jfloat y) {
    (void)env;
    (void)type;
    demo *d = (demo *)(intptr_t)handle;
    SDL_Event event = {0};
    switch (kind) {
    case org_ushpar_demo_Native_DOWN:
    case org_ushpar_demo_Native_UP:
        event.type = kind == org_ushpar_demo_Native_DOWN ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.which = (SDL_MouseID)id;
        event.button.x = x;
        event.button.y = y;
        break;
    case org_ushpar_demo_Native_MOVE_POINTER:
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.which = (SDL_MouseID)id;
        event.motion.x = x;
        event.motion.y = y;
        break;
    default:
        event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        break;
    }
    return (jint)demo_touch(d, &event);
}

JNIEXPORT jint JNICALL JNI(apply)(JNIEnv *env, jclass type, jlong handle, jint action, jint slot, jint target,
                                  jdouble value) {
    (void)env;
    (void)type;
    demo *d = (demo *)(intptr_t)handle;
    demo_touch(d, &(SDL_Event){.type = SDL_EVENT_WINDOW_FOCUS_LOST});
    if (action <= GW_NONE || action > GW_ADJUST) {
        return GW_NONE;
    }
    return (jint)demo_apply(d, (gw_intent){
                                   .action = (gw_action)action,
                                   .slot = slot,
                                   .target = target,
                                   .value = value,
                               });
}

JNIEXPORT jboolean JNICALL JNI(step)(JNIEnv *env, jclass type, jlong handle, jdouble dt) {
    (void)env;
    (void)type;
    return demo_step((demo *)(intptr_t)handle, dt);
}

JNIEXPORT jdouble JNICALL JNI(preview)(JNIEnv *env, jclass type, jlong handle, jint action) {
    (void)env;
    (void)type;
    demo *d = (demo *)(intptr_t)handle;
    if (action == GW_ADJUST) {
        return d->studio_light;
    }
    if (action == GW_SEEK && d->vinyl.preview) {
        return d->vinyl.elapsed / d->frame.duration;
    }
    if (d->input.held >= 0 && (int)d->input.held_action == action) {
        return d->input.preview;
    }
    return action == GW_SEEK ? d->frame.elapsed / d->frame.duration : d->frame.volume;
}

JNIEXPORT jlong JNICALL JNI(painter)(JNIEnv *env, jclass type, jboolean software, jboolean automatic) {
    (void)env;
    (void)type;
    painter *p = calloc(1, sizeof *p);
    if (p) {
        p->software = software;
        p->automatic = automatic;
        atomic_init(&p->cancelled, false);
    }
    return (jlong)(intptr_t)p;
}

JNIEXPORT void JNICALL JNI(capture)(JNIEnv *env, jclass type, jlong handle, jlong dest) {
    (void)env;
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    p->snapshot = *(demo *)(intptr_t)handle;
    atomic_store(&p->cancelled, false);
}

JNIEXPORT void JNICALL JNI(cancel)(JNIEnv *env, jclass type, jlong dest) {
    (void)env;
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    atomic_store(&p->cancelled, true);
}

static void close_gpu(painter *p) {
    demo_gpu_close(p->gpu);
    p->gpu = NULL;
    p->direct = false;
}

JNIEXPORT void JNICALL JNI(detach)(JNIEnv *env, jclass type, jlong dest) {
    (void)env;
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    if (p->direct) {
        close_gpu(p);
    }
}

static const uint8_t *prepare(painter *p, gw_uniforms *scene) {
    if (!p->art) {
        p->art = gw_art_open(true);
    }
    if (!p->art || !gw_art_update(p->art, &p->snapshot.frame)) {
        return NULL;
    }
    const uint8_t *atlas = gw_art_pixels(p->art);
    if (p->palette_revision != gw_art_revision(p->art)) {
        if (!usp_palette_from_rgba(atlas, GW_ART_SIDE, GW_ART_SIDE, GW_ART_W * 4, &p->palette)) {
            p->palette = usp_palette_default();
        }
        p->palette_revision = gw_art_revision(p->art);
    }
    demo_capture(&p->snapshot, &p->palette, scene);
    return atlas;
}

static demo_gpu *open_surface(JNIEnv *env, jobject surface, uint32_t w, uint32_t h, bool *cpu) {
#ifdef __ANDROID__
    ANativeWindow *window = surface ? ANativeWindow_fromSurface(env, surface) : NULL;
    if (!window) {
        return NULL;
    }
    demo_gpu *gpu = demo_gpu_open_surface(w, h, window, cpu);
    ANativeWindow_release(window);
    return gpu;
#else
    (void)env;
    (void)surface;
    return demo_gpu_open_surface(w, h, NULL, cpu);
#endif
}

JNIEXPORT jint JNICALL JNI(present)(JNIEnv *env, jclass type, jlong dest, jobject surface) {
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    int w = (int)p->snapshot.layout.width;
    int h = (int)p->snapshot.layout.height;
    if (p->software || w <= 0 || h <= 0 || atomic_load(&p->cancelled)) {
        return 0;
    }
    if (!p->direct) {
        close_gpu(p);
        p->gpu = open_surface(env, surface, (uint32_t)w, (uint32_t)h, p->automatic ? &p->software : NULL);
        if (!p->gpu) {
            return 0;
        }
        p->direct = true;
    } else if ((w != p->width || h != p->height) && !demo_gpu_resize_surface(p->gpu, (uint32_t)w, (uint32_t)h)) {
        close_gpu(p);
        return 0;
    }
    p->width = w;
    p->height = h;
    if (atomic_load(&p->cancelled)) {
        return 0;
    }
    gw_uniforms scene;
    const uint8_t *atlas = prepare(p, &scene);
    if (atlas && demo_gpu_draw(p->gpu, &scene, atlas, gw_art_revision(p->art), NULL)) {
        if (atomic_load(&p->cancelled)) {
            return 0;
        }
        if (demo_gpu_present(p->gpu)) {
            return org_ushpar_demo_Native_DIRECT;
        }
    }
    close_gpu(p);
    return 0;
}

JNIEXPORT jint JNICALL JNI(render)(JNIEnv *env, jclass type, jlong dest, jobject buffer, jboolean first_frame) {
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    int w = (int)p->snapshot.layout.width;
    int h = (int)p->snapshot.layout.height;
    uint8_t *out = buffer ? (*env)->GetDirectBufferAddress(env, buffer) : NULL;
    if (!out || w <= 0 || h <= 0 || (jlong)w * h * 4 > (*env)->GetDirectBufferCapacity(env, buffer)) {
        return 0;
    }
    gw_uniforms scene;
    const uint8_t *atlas = prepare(p, &scene);
    if (!atlas) {
        return 0;
    }
    if (!p->software && !first_frame) {
        if (!p->gpu || p->direct || w != p->width || h != p->height) {
            close_gpu(p);
            p->gpu = demo_gpu_open((uint32_t)w, (uint32_t)h, p->automatic ? &p->software : NULL);
            p->width = w;
            p->height = h;
        }
        if (demo_gpu_draw(p->gpu, &scene, atlas, gw_art_revision(p->art), out)) {
            return org_ushpar_demo_Native_BITMAP;
        }
        close_gpu(p);
        p->software = true;
    }
    return gw_software(w, h, &scene, NULL, atlas, out) ? org_ushpar_demo_Native_CPU : 0;
}

JNIEXPORT void JNICALL JNI(release)(JNIEnv *env, jclass type, jlong dest) {
    (void)env;
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    demo_gpu_close(p->gpu);
    gw_art_close(p->art);
    free(p);
}

JNIEXPORT jint JNICALL JNI(artSide)(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return GW_ART_SIDE;
}

JNIEXPORT jlong JNICALL JNI(artwork)(JNIEnv *env, jclass type, jlong dest, jlong revision, jobject buffer) {
    (void)type;
    painter *p = (painter *)(intptr_t)dest;
    if (!p->art) {
        return 0;
    }
    uint64_t current = gw_art_revision(p->art);
    if ((uint64_t)revision != current) {
        enum { BYTES = GW_ART_W * GW_ART_H * 4 };
        uint8_t *pixels = (*env)->GetDirectBufferAddress(env, buffer);
        if (!pixels || (*env)->GetDirectBufferCapacity(env, buffer) != BYTES) {
            return 0;
        }
        memcpy(pixels, gw_art_pixels(p->art), BYTES);
    }
    return (jlong)current;
}

JNIEXPORT jobjectArray JNICALL JNI(designs)(JNIEnv *env, jclass type) {
    (void)type;
    jclass string = (*env)->FindClass(env, "java/lang/String");
    if (!string) {
        return NULL;
    }
    jobjectArray names = (*env)->NewObjectArray(env, GW_STYLES, string, NULL);
    if (!names) {
        return NULL;
    }
    for (int i = 0; i < GW_STYLES; i++) {
        const gw_program *program = gw_builtin((gw_style)i);
        jstring title = (*env)->NewStringUTF(env, program->manifest.title);
        if (!title) {
            return NULL;
        }
        (*env)->SetObjectArrayElement(env, names, i, title);
        (*env)->DeleteLocalRef(env, title);
        if ((*env)->ExceptionCheck(env)) {
            return NULL;
        }
    }
    return names;
}

JNIEXPORT jfloat JNICALL JNI(quality)(JNIEnv *env, jclass type, jlong handle, jdouble now_ms, jdouble work_ms,
                                      jboolean low_power, jint thermal, jdouble refresh_hz) {
    (void)type;
    (void)env;
    demo *d = (demo *)(intptr_t)handle;
    usp_quality_scene scene = {
        .playing = d->frame.playing,
        .reduced_motion = d->reduced,
        .low_power = low_power,
        .thermal = (usp_quality_thermal)thermal,
        .refresh_hz = refresh_hz,
    };
    usp_quality_decision next = usp_quality_plan(&d->quality, now_ms, &scene);
    if (next.render && !d->reduced) {
        // Worker wall time includes the submission fence and presentation or
        // readback. It bounds the completed draw, including host overhead.
        usp_quality_record(&d->quality, &(usp_quality_sample){
                                            .timestamp_ms = now_ms,
                                            .work_ms = work_ms,
                                            .timing = USP_QUALITY_TIMING_GPU,
                                        });
    }
    return next.optical_scale;
}

JNIEXPORT jboolean JNICALL JNI(scrubbing)(JNIEnv *env, jclass type, jlong handle) {
    (void)type;
    (void)env;
    const demo *d = (demo *)(intptr_t)handle;
    return d->style == GW_GROOVE && (d->vinyl.active || (!d->frame.playing && gw_platter_needs_frame(&d->platter)));
}
