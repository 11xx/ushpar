package org.ushpar.demo;

import android.graphics.Bitmap;
import android.graphics.SurfaceTexture;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;
import android.view.Surface;
import android.view.TextureView;
import android.view.View;

import java.nio.ByteBuffer;
import java.util.Locale;

/** The main thread submits one snapshot. Ownership returns only after the worker posts completion. */
final class Frames implements TextureView.SurfaceTextureListener {
    private final Handler main = new Handler(Looper.getMainLooper());
    private final HandlerThread thread = new HandlerThread("Ushpar renderer");
    private final Handler worker;
    private final long painter;
    private final PlayerView owner;
    private ByteBuffer pixels;
    private final int side = Native.artSide();
    private final ByteBuffer covers = ByteBuffer.allocateDirect(side * side * 6 * 4);
    private long revision;
    Bitmap atlas;
    private boolean busy, closed, fallback;
    private volatile int generation;
    private final TextureView texture;
    private final boolean software;
    private Surface surface;
    private int surfaceWidth, surfaceHeight;
    private final Runnable timeout = this::useBitmap;
    private int lastWidth, lastHeight, samples;
    private double workTotal;
    Bitmap bitmap;
    int backend;

    Frames(PlayerView view, boolean software, boolean direct, boolean automatic) {
        owner = view;
        this.software = software;
        painter = Native.painter(software, automatic);
        if (painter == 0) throw new OutOfMemoryError("player renderer");
        thread.start();
        worker = new Handler(thread.getLooper());
        texture = direct && !software ? new TextureView(view.getContext()) : null;
        if (texture != null) {
            texture.setSurfaceTextureListener(this);
            texture.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
            texture.setPivotX(0);
            texture.setPivotY(0);
            owner.addView(texture);
        }
    }

    void measure(int width, int height) {
        if (texture == null) return;
        texture.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
    }

    void layout(float sx, float sy) {
        if (texture == null) return;
        texture.setScaleX(sx);
        texture.setScaleY(sy);
        texture.layout(0, 0, texture.getMeasuredWidth(), texture.getMeasuredHeight());
    }

    @Override public void onSurfaceTextureAvailable(SurfaceTexture source, int width, int height) {
        if (closed) return;
        lastWidth = 0;
        surface = new Surface(source);
        onSurfaceTextureSizeChanged(source, width, height);
    }

    @Override public void onSurfaceTextureSizeChanged(SurfaceTexture source, int width, int height) {
        if (closed) return;
        cancel();
        fallback = false;
        surfaceWidth = width;
        surfaceHeight = height;
        owner.surfaceChanged(false);
    }

    @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture source) {
        if (!closed) {
            cancel();
            retireSurface();
            owner.surfaceChanged(true);
        }
        // Abandon the consumer now so an outstanding dequeue can wake up.
        // The worker owns a separate producer reference through its last draw.
        return true;
    }

    @Override public void onSurfaceTextureUpdated(SurfaceTexture source) {}

    private void retireSurface() {
        Surface previous = surface;
        surface = null;
        if (previous == null) return;
        worker.post(() -> {
            Native.detach(painter);
            previous.release();
        });
    }

    void cancel() {
        if (closed) return;
        generation++;
        main.removeCallbacks(timeout);
        if (busy) Native.cancel(painter);
    }

    private void useBitmap() {
        if (closed) return;
        Log.w("Ushpar", "Texture unavailable, using bitmap");
        fallback = true;
        owner.surfaceChanged(false);
    }

    boolean submit(long model, int width, int height) {
        if (closed || busy || width <= 0 || height <= 0) return false;
        boolean preview = !software && backend == 0;
        Surface target = null;
        if (!preview && texture != null && !fallback) {
            if (surface == null || width != surfaceWidth || height != surfaceHeight) {
                if (!main.hasCallbacks(timeout)) main.postDelayed(timeout, 1500);
                return false;
            }
            target = surface;
        }
        int ticket = generation;
        Surface destination = target;
        Native.capture(model, painter);
        busy = true;
        worker.post(() -> draw(ticket, width, height, destination, preview));
        return true;
    }

    private void draw(int ticket, int width, int height, Surface target, boolean preview) {
        long begin = System.nanoTime();
        int result = target == null ? 0 : Native.present(painter, target);
        if (result == 0 && ticket == generation) {
            if (target != null) Log.i("Ushpar", "Direct presentation unavailable, using bitmap");
            int size = width * height * 4;
            if (pixels == null || pixels.capacity() != size) pixels = ByteBuffer.allocateDirect(size);
            result = Native.render(painter, pixels, preview);
        }
        long updated = result == 0 || ticket != generation ? 0 : Native.artwork(painter, revision, covers);
        double workMs = (System.nanoTime() - begin) * 1e-6;
        int completed = result;
        main.post(() -> {
            if (closed) return;
            busy = false;
            if (ticket == generation && completed != 0) {
                fallback = !preview && completed != Native.DIRECT;
                publish(width, height, updated, completed, workMs);
            }
            if (preview && ticket == generation && completed != 0) {
                owner.surfaceChanged(false);
            } else {
                owner.completed(ticket == generation, completed, workMs);
            }
        });
    }

    static String name(int result) {
        return switch (result) {
            case Native.DIRECT -> "Vulkan direct";
            case Native.BITMAP -> "Vulkan bitmap";
            case Native.CPU -> "CPU";
            default -> "Renderer unavailable";
        };
    }

    private void publish(int width, int height, long updated, int result, double workMs) {
        if (result == Native.DIRECT) {
            bitmap = null;
        } else {
            if (bitmap == null || bitmap.getWidth() != width || bitmap.getHeight() != height) {
                bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
            }
            pixels.rewind();
            bitmap.copyPixelsFromBuffer(pixels);
        }
        if (updated != revision && updated != 0) {
            if (atlas == null) atlas = Bitmap.createBitmap(3*side, 2*side, Bitmap.Config.ARGB_8888);
            covers.rewind();
            atlas.copyPixelsFromBuffer(covers);
            revision = updated;
        }
        if (backend != result || width != lastWidth || height != lastHeight) {
            String phase = lastWidth == 0 ? "initial" : "target change";
            Log.i("Ushpar", String.format(Locale.ROOT, "%s %dx%d %s worker %.2f ms",
                    name(result), width, height, phase, workMs));
            lastWidth = width;
            lastHeight = height;
            samples = 0;
            workTotal = 0;
        } else {
            samples++;
            workTotal += workMs;
            if (samples == 1 || samples % 30 == 0) {
                Log.i("Ushpar", String.format(Locale.ROOT, "%s %dx%d worker mean %.2f ms over %d frames",
                        name(result), width, height, workTotal / samples, samples));
            }
        }
        backend = result;
    }

    void close() {
        cancel();
        closed = true;
        retireSurface();
        worker.post(() -> Native.release(painter));
        thread.quitSafely();
    }
}
