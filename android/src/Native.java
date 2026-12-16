package org.ushpar.demo;

import java.nio.ByteBuffer;

final class Native {
    static { System.loadLibrary("ushpar"); }

    static final int CPU = 1, BITMAP = 2, DIRECT = 3;
    static final int EXIT = 1, SWITCH = 2, MOTION = 3, QUEUE = 4, VOLUME = 5,
            LIKE = 6, SHUFFLE = 7, PREVIOUS = 8, TOGGLE = 9, FORWARD = 10,
            REPEAT = 11, SEEK = 12, PLAY = 13, MOVE = 14, ADJUST = 15;
    static final int PLATTER = 18, HERO = 20, BYLINE = 21, TRACK = 22, DIAL = 23, FOOTER = 24,
            ARTWORK = 25, VOLUME_RAIL = 26, COVER = 27;
    static final int DOWN = 0, UP = 1, MOVE_POINTER = 2, CANCEL = 3;
    static final int GLASS = 0, GROOVE = 2, AURORA = 3;
    static final int DESIGN = 0, ELAPSED = 1, LEVEL = 2, PLAYING = 3, SHUFFLED = 4,
            LOOP = 5, QUIET = 6, STATE_SIZE = 22;

    static native String[] designs();
    static native long open(double[] saved);
    static native void close(long model);
    static native void save(long model, double[] state);
    static native void layout(long model, int w, int h, float density, boolean reduced, PlayerView view);
    static native int touch(long model, int type, int id, float x, float y);
    static native int apply(long model, int action, int slot, int target, double fraction);
    static native boolean step(long model, double dt);
    static native double preview(long model, int action);
    static native boolean scrubbing(long model);
    static native float quality(long model, double nowMs, double workMs, boolean lowPower, int thermal, double refreshHz);
    static native long painter(boolean software, boolean automatic);
    static native void capture(long model, long painter);
    static native void cancel(long painter);
    // The device supplies an android.view.Surface. Host tests use a headless swapchain.
    static native int present(long painter, Object surface);
    static native void detach(long painter);
    static native int render(long painter, ByteBuffer pixels, boolean firstFrame);
    static native long artwork(long painter, long revision, ByteBuffer atlas);
    static native int artSide();
    static native void release(long painter);

    private Native() {}
}
