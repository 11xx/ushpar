package org.ushpar.demo;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.PowerManager;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import android.widget.Toast;

import java.util.Locale;

import static org.ushpar.demo.Native.*;

final class PlayerView extends ViewGroup {
    private static final String[] DESIGNS = Native.designs();
    private static final int[] ACTIONS = {SWITCH, VOLUME, MOTION, EXIT, PLATTER, ADJUST, LIKE, SEEK, SHUFFLE,
            PREVIOUS, TOGGLE, FORWARD, REPEAT, QUEUE, PLAY};
    // PLAY occupies five consecutive view indices, including the numeric ADJUST action.
    private static final int NEXT = 5, LIGHT_VIEW = PLATTER + 1;
    private static final double SCENE_PIXELS = 1_280_000.0;
    private final Activity host;
    private final Frames frames;
    private final View prints;
    private final long model;
    private final Paint bitmapPaint = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Paint timePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Rect source = new Rect();
    private final RectF destination = new RectF();
    private final Rect area = new Rect();
    private final TextView title;
    private final TextView byline;
    private final TextView legend;
    private final RectF[] boxes = new RectF[COVER + NEXT];
    private final String[] names = new String[COVER + NEXT];
    private final Control[] controls = new Control[LIGHT_VIEW + 1];
    private final double[] current = new double[STATE_SIZE];
    private final float density;
    private final PowerManager power;
    private float tier = .5f;
    private long nextPoll;
    private boolean powerSaver;
    private int heat;
    private final Runnable tick = this::tick;
    private boolean active, closed, systemReduced, portrait, liked;
    private int w, h, visible, duration, pointer = -1, lightSlot = -1;
    private float sx = 1f, sy = 1f;
    private long last;
    private int shownTime = -1;
    private String position = "", total = "";
    private String backend = "Demo";
    private boolean pending, stale, cardDown, turned;
    private AlertDialog dialog;

    PlayerView(Activity activity, double[] saved, boolean software, boolean direct, boolean automatic) {
        super(activity);
        host = activity;
        power = host.getSystemService(PowerManager.class);
        density = getResources().getDisplayMetrics().density;
        model = Native.open(saved);
        if (model == 0) throw new OutOfMemoryError("player scene");
        frames = new Frames(this, software, direct, automatic);
        prints = new View(host) {
            @Override protected void onDraw(Canvas canvas) { drawPrints(canvas); }
        };
        prints.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        addView(prints);
        setBackgroundColor(0xff070d14);
        for (int i = 0; i < boxes.length; i++) boxes[i] = new RectF();
        title = label(true);
        byline = label(false);
        legend = label(false);
        for (int action : ACTIONS) {
            if (action == PLAY) {
                for (int i = 1; i <= NEXT; i++) addControl(action, i);
            } else addControl(action, 0);
        }
        Native.save(model, current);
        timePaint.setColor(0xfffff4ea);
        timePaint.setShadowLayer(2* density, 0, density, 0xff000000);
        timePaint.setTypeface(android.graphics.Typeface.create("sans-serif-medium", 0));
    }

    private TextView label(boolean hero) {
        TextView v = new TextView(host);
        v.setTextColor(hero ? 0xfffff4e4 : 0xffe7e4df);
        v.setSingleLine();
        v.setEllipsize(android.text.TextUtils.TruncateAt.END);
        v.setIncludeFontPadding(false);
        v.setTypeface(android.graphics.Typeface.create(hero ? "serif" : "sans-serif-medium", 0));
        v.setShadowLayer(3 * density, 0, density, 0xcc000000);
        addView(v);
        return v;
    }

    private void addControl(int action, int slot) {
        Control v = new Control(this, action, slot);
        controls[index(action, slot)] = v;
        addView(v);
    }

    private static int index(int role, int slot) {
        if (role == ADJUST) return LIGHT_VIEW;
        return (role == PLAY || role == COVER) ? role + slot - 1 : role;
    }

    double[] state() {
        double[] snapshot = new double[STATE_SIZE];
        Native.save(model, snapshot);
        return snapshot;
    }

    private boolean quiet() { return systemReduced || current[QUIET] != 0; }
    boolean playing() { return current[PLAYING] != 0; }
    boolean enabledMotion() { return !quiet(); }
    boolean favorite() { return liked; }
    boolean shuffle() { return current[SHUFFLED] != 0; }
    int repeat() { return (int)current[LOOP]; }
    String design() { return DESIGNS[(int)current[DESIGN]]; }
    boolean darkCrystal() { return current[DESIGN] == AURORA; }
    int count() { return visible; }

    void setActive(boolean value) {
        if (closed || active == value) return;
        if (active) {
            cancelGesture();
            advance();
        }
        active = value;
        last = SystemClock.uptimeMillis();
        if (!active) {
            removeCallbacks(tick);
            frames.cancel();
        } else refresh();
    }

    void setReduced(boolean value) {
        if (value == systemReduced) return;
        systemReduced = value;
        refresh();
    }

    private boolean advance() {
        long now = SystemClock.uptimeMillis();
        boolean changed = Native.step(model, (now - last) / 1000.0);
        last = now;
        return changed;
    }

    private void tick() {
        if (!active) return;
        if (advance()) refresh();
        else {
            Native.save(model, current);
            drawFrame();
        }
    }

    void surfaceChanged(boolean lost) {
        if (closed) return;
        if (lost) {
            cancelGesture();
            stale = true;
        }
        drawFrame();
    }

    private void drawFrame() {
        if (!active || w == 0 || h == 0) return;
        pending = !frames.submit(model, w, h);
        prints.invalidate();
        controls[SEEK].invalidate();
        controls[VOLUME].invalidate();
    }

    void completed(boolean valid, int result, double workMs) {
        if (!active) return;
        if (valid && result != 0) stale = false;
        if (!valid || pending) {
            drawFrame();
            return;
        }
        String next = (result == 0 ? "" : "Demo · ") + Frames.name(result);
        boolean vulkan = result == DIRECT || result == BITMAP;
        if (!backend.equals(next)) {
            backend = next;
            legend.setText(backend);
        }
        prints.invalidate();
        removeCallbacks(tick);
        boolean scrubbing = Native.scrubbing(model);
        if (result != 0 && (playing() || scrubbing)) {
            long now = SystemClock.uptimeMillis();
            if (now >= nextPoll) {
                powerSaver = power.isPowerSaveMode();
                int status = power.getCurrentThermalStatus();
                heat = status >= PowerManager.THERMAL_STATUS_CRITICAL ? 3
                        : status >= PowerManager.THERMAL_STATUS_SEVERE ? 2
                        : status >= PowerManager.THERMAL_STATUS_LIGHT ? 1 : 0;
                nextPoll = now + 1000;
            }
            android.view.Display display = getDisplay();
            float refreshHz = display == null ? 60f : display.getRefreshRate();
            if (!(refreshHz >= 24f && refreshHz <= 360f)) refreshHz = 60f;
            float requested = vulkan ? Native.quality(model, now, workMs, powerSaver, heat, refreshHz) : .5f;
            if (requested != tier && pointer < 0 && !scrubbing) {
                tier = requested;
                if (resize(area.width(), area.height())) {
                    refresh();
                    return;
                }
            }
            if (quiet() && !scrubbing) {
                postDelayed(tick, Math.max(0, 1000 - (SystemClock.uptimeMillis() - last)));
            } else {
                float limit = powerSaver || heat >= 2 ? 30 : vulkan ? 240 : 60;
                int pulses = Math.max(1, (int)Math.ceil(refreshHz / (limit + .5f)));
                // Rejoin vsync after each completed draw. Never queue a second snapshot.
                long delay = Math.round(1000f * (pulses - 1) / refreshHz);
                postOnAnimationDelayed(tick, Math.max(0, delay - (SystemClock.uptimeMillis() - last)));
            }
        }
    }

    private void refresh() {
        if (closed || w == 0 || h == 0) return;
        frames.cancel();
        stale = true;
        Native.save(model, current);
        lightSlot = -1;
        Native.layout(model, w, h, density / sx, systemReduced, this);
        if (lightSlot >= 0) {
            RectF record = boxes[PLATTER], light = boxes[LIGHT_VIEW];
            if (RectF.intersects(record, light)) record.left = light.right;
            controls[LIGHT_VIEW].lightChanged();
        }
        title.setText(names[HERO]);
        byline.setText(names[BYLINE] + "  ·  " + names[ARTWORK]);
        legend.setText(backend);
        for (Control control : controls) {
            if (control == null) continue;
            int slot = control.slot;
            boolean shown = switch (control.action) {
                case ADJUST -> lightSlot >= 0;
                case PLATTER -> current[DESIGN] == GROOVE;
                case PLAY -> slot <= visible;
                default -> true;
            };
            control.setVisibility(shown ? VISIBLE : GONE);
            if (!shown) continue;
            String label = names[index(control.action, slot)];
            if (control.action == PLATTER) label = playing() ? "Record, pause" : "Record, play";
            if (control.action == SWITCH) label = "Choose design, " + design();
            if (control.action == MOTION && systemReduced) label = "Motion disabled by Android";
            control.setContentDescription(label);
            control.setEnabled(control.action != MOTION || !systemReduced);
            control.invalidate();
        }
        requestLayout();
        drawFrame();
    }

    // Layout and hit-test coordinates share the renderer's pixel grid.
    void place(int role, int slot, String name, float x, float y, float width, float height) {
        int i = index(role, slot);
        boxes[i].set(sx*x, sy*y, sx*(x + width), sy*(y + height));
        names[i] = name;
        if (role == ADJUST) lightSlot = slot;
        if (role == HERO) liked = slot != 0;
        if (role == ARTWORK) {
            turned = slot != 0;
            boxes[PLATTER].set(boxes[ARTWORK]);
            boxes[PLATTER].inset(.08f * width * sx, .08f * height * sy);
        }
        if (role == FOOTER) visible = slot;
        if (role == TRACK) {
            duration = slot;
            total = time(duration);
        }
        if (role == DIAL) portrait = slot != 0;
    }

    private boolean resize(int width, int height) {
        double scale = Math.min(1, tier * Math.sqrt(SCENE_PIXELS / ((double)width * height)));
        int oldWidth = w, oldHeight = h;
        w = Math.max(1, (int)Math.round(width * scale));
        h = Math.max(1, (int)Math.round(height * scale));
        sx = (float)width / w;
        sy = (float)height / h;
        return oldWidth != w || oldHeight != h;
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        int width = MeasureSpec.getSize(widthSpec);
        int height = MeasureSpec.getSize(heightSpec);
        setMeasuredDimension(width, height);
        if (closed) return;
        if (width == 0 || height == 0) {
            cancelGesture();
            frames.cancel();
            area.setEmpty();
            w = h = 0;
            return;
        }
        if (width != area.width() || height != area.height()) {
            cancelGesture();
            area.set(0, 0, width, height);
            resize(width, height);
            refresh();
        }
        frames.measure(w, h);
        prints.measure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY));
        for (Control control : controls) {
            if (control == null || control.getVisibility() != VISIBLE) continue;
            RectF b = boxes[index(control.action, control.slot)];
            measureBox(control, b);
        }
        boolean center = portrait || current[DESIGN] == AURORA;
        measureLabel(title, boxes[HERO], 35, center);
        measureLabel(byline, boxes[BYLINE], 16, center);
        measureLabel(legend, legendBox(), 13, false);
    }

    private RectF legendBox() {
        RectF footer = boxes[FOOTER], queue = boxes[QUEUE];
        return new RectF(footer.left, queue.top, queue.left, queue.bottom);
    }

    private void measureLabel(TextView label, RectF box, float sp, boolean center) {
        label.setGravity(android.view.Gravity.CENTER_VERTICAL |
                (center ? android.view.Gravity.CENTER_HORIZONTAL : android.view.Gravity.START));
        float fontScale = getResources().getConfiguration().fontScale;
        float size = Math.min(box.height() * .76f, sp * density * fontScale);
        label.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, Math.max(1, size));
        measureBox(label, box);
    }

    private static void measureBox(View view, RectF box) {
        view.measure(MeasureSpec.makeMeasureSpec(Math.max(0, Math.round(box.width())), MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(Math.max(0, Math.round(box.height())), MeasureSpec.EXACTLY));
    }

    private static void layoutBox(View view, RectF box) {
        int x = Math.round(box.left), y = Math.round(box.top);
        view.layout(x, y, x + view.getMeasuredWidth(), y + view.getMeasuredHeight());
    }

    @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        frames.layout(sx, sy);
        prints.layout(0, 0, prints.getMeasuredWidth(), prints.getMeasuredHeight());
        layoutBox(title, boxes[HERO]);
        layoutBox(byline, boxes[BYLINE]);
        layoutBox(legend, legendBox());
        for (Control c : controls) {
            if (c != null && c.getVisibility() == VISIBLE) layoutBox(c, boxes[index(c.action, c.slot)]);
        }
    }

    private void drawPrints(Canvas canvas) {
        if (frames.bitmap != null) canvas.drawBitmap(frames.bitmap, null, area, bitmapPaint);
        if (!stale && !cardDown && frames.atlas != null) {
            if (!turned && current[DESIGN] != GROOVE) printCover(canvas, 0, boxes[ARTWORK]);
            for (int i = 1; i <= visible; i++) printCover(canvas, i, cover(i));
        }
        if (duration > 0) {
            RectF track = boxes[TRACK];
            float size = Math.min(12*density*getResources().getConfiguration().fontScale,
                    Math.min(track.width() * .081f, getHeight() * .036f));
            timePaint.setTextSize(size);
            float baseline = track.bottom + 1.13f*size;
            int elapsed = (int)(value(SEEK) * duration);
            if (elapsed != shownTime) {
                shownTime = elapsed;
                position = time(elapsed);
            }
            timePaint.setTextAlign(Paint.Align.LEFT);
            canvas.drawText(position, track.left, baseline, timePaint);
            timePaint.setTextAlign(Paint.Align.RIGHT);
            canvas.drawText(total, track.right, baseline, timePaint);
        }
    }

    private void printCover(Canvas canvas, int slot, RectF rect) {
        int side = frames.atlas.getWidth() / 3;
        int x = slot % 3 * side, y = slot / 3 * side;
        source.set(x, y, x + side, y + side);
        destination.set(rect);
        float inset;
        if (frames.backend == DIRECT || frames.backend == BITMAP) {
            float bevel = slot == 0 ? (current[DESIGN] == GLASS ? .078f : .022f) : .086f;
            inset = Math.max(1.3f*sx, bevel * rect.width());
        } else {
            inset = current[DESIGN] == GLASS ? (slot == 0 ? .018f : .026f)*rect.width() : .008f*rect.width();
        }
        destination.inset(inset, inset);
        if (destination.width() > 0) canvas.drawBitmap(frames.atlas, source, destination, bitmapPaint);
    }

    RectF volumeRail() {
        return boxes[VOLUME_RAIL];
    }

    String trackName(int slot) { return names[COVER + slot - 1]; }
    RectF cover(int slot) { return boxes[COVER + slot - 1]; }
    boolean vertical() { return portrait; }
    double value(int action) {
        if (closed || duration == 0) return 0;
        return Native.preview(model, action);
    }
    int duration() { return duration; }
    static String time(int seconds) { return String.format(Locale.ROOT, "%d:%02d", seconds / 60, seconds % 60); }

    @Override public boolean onInterceptTouchEvent(MotionEvent event) { return true; }

    private void cancelGesture() {
        pointer = -1;
        cardDown = false;
        Native.touch(model, CANCEL, 0, 0, 0);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!active) return false;
        int kind = e.getActionMasked();
        if (kind == MotionEvent.ACTION_POINTER_DOWN) return true;
        if (kind == MotionEvent.ACTION_POINTER_UP) {
            if (e.getPointerId(e.getActionIndex()) != pointer) return true;
            kind = MotionEvent.ACTION_UP;
        }
        if (kind == MotionEvent.ACTION_DOWN) pointer = e.getPointerId(0);
        int i = e.findPointerIndex(pointer);
        if (kind == MotionEvent.ACTION_CANCEL || i < 0) {
            cancelGesture();
            refresh();
            return true;
        }
        if (kind == MotionEvent.ACTION_DOWN) cardDown = e.getY(i) >= boxes[PLAY].top;
        if (advance()) refresh();
        int action = Native.touch(model, kind, pointer, e.getX(i) / sx, e.getY(i) / sy);
        if (action == ADJUST) controls[LIGHT_VIEW].lightChanged();
        if (kind == MotionEvent.ACTION_UP) {
            pointer = -1;
            cardDown = false;
            resolve(action);
        } else {
            drawFrame();
        }
        return true;
    }

    void activate(int action, int slot, int target, double fraction) {
        if (!active) return;
        pointer = -1;
        cardDown = false;
        if (advance()) {
            refresh();
            return;
        }
        if (action == MOTION && systemReduced) {
            Toast.makeText(host, "Motion disabled by Android", Toast.LENGTH_SHORT).show();
            return;
        }
        if (action == SWITCH || action == QUEUE) resolve(action);
        else {
            int result = Native.apply(model, action, action == ADJUST ? lightSlot : slot, target, fraction);
            resolve(result);
            if (result == MOVE && controls[index(PLAY, slot)].isFocused()) {
                controls[index(PLAY, target)].requestFocus();
            }
        }
    }

    private void resolve(int action) {
        if (action == EXIT) {
            host.finish();
        } else if (action == SWITCH) {
            dialog = new AlertDialog.Builder(host).setTitle("Choose design")
                    .setSingleChoiceItems(DESIGNS, (int)current[DESIGN], (d, choice) -> {
                        Native.apply(model, SWITCH, 0, 0, choice);
                        d.dismiss();
                        refresh();
                    }).show();
        } else if (action == QUEUE) {
            String[] items = new String[NEXT];
            for (int i = 0; i < NEXT; i++) items[i] = trackName(i + 1);
            dialog = new AlertDialog.Builder(host).setTitle("Play from demo queue")
                    .setItems(items, (d, choice) -> {
                        Native.apply(model, PLAY, choice + 1, 0, 0);
                        refresh();
                    }).show();
        } else {
            if (action == MOVE) Toast.makeText(host, "Queue reordered", Toast.LENGTH_SHORT).show();
            refresh();
        }
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (!active || event.getAction() != KeyEvent.ACTION_DOWN || event.isAltPressed() ||
                event.isCtrlPressed() || event.isMetaPressed()) return super.dispatchKeyEvent(event);
        int code = event.getKeyCode();
        if (code == KeyEvent.KEYCODE_SPACE && controls[LIGHT_VIEW].isFocused()) return true;
        if (code >= KeyEvent.KEYCODE_1 && code <= KeyEvent.KEYCODE_4) {
            Native.apply(model, SWITCH, 0, 0, code - KeyEvent.KEYCODE_1);
            refresh();
            return true;
        }
        if (event.getRepeatCount() == 0) {
            int action = switch (code) {
                case KeyEvent.KEYCODE_SPACE -> TOGGLE;
                case KeyEvent.KEYCODE_M -> MOTION;
                case KeyEvent.KEYCODE_Q -> QUEUE;
                case KeyEvent.KEYCODE_P -> PREVIOUS;
                case KeyEvent.KEYCODE_N -> FORWARD;
                case KeyEvent.KEYCODE_V -> SWITCH;
                default -> 0;
            };
            if (action != 0) {
                activate(action, 0, 0, 0);
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    void close() {
        setActive(false);
        closed = true;
        if (dialog != null) dialog.dismiss();
        frames.close();
        Native.close(model);
    }
}
