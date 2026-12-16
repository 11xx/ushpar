package org.ushpar.demo;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.os.Bundle;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.KeyEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import android.widget.SeekBar;

import static org.ushpar.demo.Native.*;

final class Control extends View {
    private static final int EARLIER = 0x01020001, LATER = 0x01020002;
    private static final int LIGHT = 0xfffff4ea, GOLD = 0xffffb469;
    private final PlayerView owner;
    private final TextPaint paint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private RadialGradient bead;
    private float beadSize;
    private final Path path = new Path();
    private final float dp;
    final int action, slot;

    Control(PlayerView owner, int action, int slot) {
        super(owner.getContext());
        this.owner = owner;
        this.action = action;
        this.slot = slot;
        dp = getResources().getDisplayMetrics().density;
        setFocusable(true);
        setClickable(true);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        setDefaultFocusHighlightEnabled(false);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
    }

    private int target() { return action == PLATTER ? SEEK : action; }
    private boolean slider() { return target() == SEEK || action == VOLUME || action == ADJUST; }

    void lightChanged() {
        long tenths = Math.round(owner.value(ADJUST) * 1000);
        setStateDescription(tenths / 10 + (tenths % 10 == 0 ? "%" : "." + tenths % 10 + "%"));
    }

    @Override public CharSequence getAccessibilityClassName() {
        return slider() ? SeekBar.class.getName() : Button.class.getName();
    }

    @SuppressWarnings("deprecation") // The two-state setter is available from API 30.
    private static void markChecked(AccessibilityNodeInfo info, boolean checked) {
        info.setCheckable(true);
        info.setChecked(checked);
    }

    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        if (slider()) {
            float value = (float)(owner.value(target()) * 100);
            int kind = action == ADJUST ? AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT
                    : AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_INT;
            info.setRangeInfo(new AccessibilityNodeInfo.RangeInfo(
                    kind, 0, 100, action == ADJUST ? value : Math.round(value)));
            if (target() == SEEK) {
                int position = (int)(owner.value(target()) * owner.duration());
                info.setStateDescription(PlayerView.time(position) + " of " + PlayerView.time(owner.duration()));
            } else if (action != ADJUST) info.setStateDescription(Math.round(value) + "%");
            info.setScrollable(true);
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);
            if (owner.value(target()) < 1) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
            if (owner.value(target()) > 0) info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
        } else if (action == PLAY) {
            if (slot > 1) info.addAction(new AccessibilityNodeInfo.AccessibilityAction(EARLIER, "Move earlier"));
            if (slot < owner.count()) info.addAction(new AccessibilityNodeInfo.AccessibilityAction(LATER, "Move later"));
        } else if (action == SHUFFLE || action == LIKE || action == MOTION) {
            markChecked(info, action == LIKE ? owner.favorite()
                    : action == SHUFFLE ? owner.shuffle() : owner.enabledMotion());
        } else if (action == REPEAT) {
            info.setStateDescription(switch (owner.repeat()) { case 1 -> "All"; case 2 -> "One"; default -> "Off"; });
        }
    }

    private boolean move(int delta) {
        int dst = slot + delta;
        if (dst < 1 || dst > owner.count()) return false;
        owner.activate(MOVE, slot, dst, 0);
        return true;
    }

    private boolean step(double delta) {
        double amount = target() == SEEK ? (action == PLATTER ? 1.0 : 5.0) / owner.duration() : .05;
        double next = Math.min(1, Math.max(0, owner.value(target()) + delta * amount));
        owner.activate(target(), 0, 0, next);
        return true;
    }

    @Override public boolean performAccessibilityAction(int id, Bundle args) {
        if (slider()) {
            if (id == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) return step(1);
            if (id == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) return step(-1);
            if (id == AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId() && args != null &&
                    args.containsKey(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE)) {
                float value = args.getFloat(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE);
                if (!Float.isFinite(value) || value < 0 || value > 100) return false;
                owner.activate(target(), 0, 0, value / 100.0);
                return true;
            }
        }
        if (action == PLAY && (id == EARLIER || id == LATER)) return move(id == EARLIER ? -1 : 1);
        return super.performAccessibilityAction(id, args);
    }

    @Override public boolean onKeyDown(int code, KeyEvent event) {
        if (action == ADJUST && (code == KeyEvent.KEYCODE_MOVE_HOME || code == KeyEvent.KEYCODE_MOVE_END)) {
            owner.activate(ADJUST, 0, 0, code == KeyEvent.KEYCODE_MOVE_HOME ? 0 : 1);
            return true;
        }
        if (code == KeyEvent.KEYCODE_DPAD_LEFT || code == KeyEvent.KEYCODE_DPAD_RIGHT) {
            int delta = code == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : -1;
            if (slider()) return step(action == ADJUST && event.isShiftPressed() ? .1 * delta : delta);
            if (action == PLAY && event.isShiftPressed()) return move(delta);
        }
        return super.onKeyDown(code, event);
    }

    @Override public boolean performClick() {
        super.performClick();
        if (action == PLATTER) owner.activate(TOGGLE, 0, 0, 0);
        else if (slider()) return step(1);
        else owner.activate(action, slot, 0, 0);
        return true;
    }

    @Override protected void onDraw(Canvas canvas) {
        float w = getWidth(), h = getHeight();
        if (isFocused()) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp * 2);
            paint.setColor(GOLD);
            canvas.drawRoundRect(dp, dp, w - dp, h - dp, 7*dp, 7*dp, paint);
        }
        if (action == PLAY) {
            RectF rect = owner.cover(slot);
            if (owner.vertical()) {
                float y = rect.bottom - getTop();
                label(canvas, owner.trackName(slot), 3*dp, y, w-6*dp, h-y, 12);
            } else {
                float x = rect.right - getLeft() + 4*dp;
                label(canvas, owner.trackName(slot), x, 0, w-x-2*dp, h, 12);
            }
        } else if (action == SWITCH) {
            label(canvas, owner.design() + "  ▾", dp, 0, w-2*dp, h, 16);
        } else if (action == QUEUE) {
            label(canvas, "Queue  ›", 0, 0, w, h, 14);
        } else if (action == VOLUME) {
            volume(canvas);
        } else if (!slider()) {
            float side = Math.min(w, h);
            float glyph = action == TOGGLE ? side * .47f : Math.min(26*dp, side * .68f);
            canvas.save();
            canvas.translate(w * .5f, h * .5f);
            canvas.scale(glyph / 24, glyph / 24);
            icon(canvas);
            canvas.restore();
        }
    }

    private void volume(Canvas c) {
        RectF rail = owner.volumeRail();
        float left = rail.left - getLeft(), y = rail.centerY() - getTop();
        float x = left + rail.width() * (float)owner.value(VOLUME);
        float r = Math.min(getHeight() * .21f, 7*dp);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.6f*dp);
        paint.setColor(0xff625b57);
        c.drawLine(left, y, left+rail.width(), y, paint);
        paint.setColor(0xffffdaaa);
        c.drawLine(left,y,x,y,paint);
        if (bead == null || r != beadSize) {
            beadSize = r;
            bead = new RadialGradient(-.28f*r, -.45f*r, 1.56f*r,
                    new int[]{0xfffffcf6, 0xffebbd90, 0xff996343, 0xffedaa61, 0xffffe3b4},
                    new float[]{0, .19f, .54f, .82f, 1}, Shader.TileMode.CLAMP);
        }
        c.save();
        c.translate(x,y);
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(bead);
        c.drawCircle(0,0,r,paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(.7f*dp);
        paint.setColor(0xfff5d3a3);
        c.drawCircle(0,0,r,paint);
        c.restore();
    }

    private void label(Canvas canvas, String text, float x, float y, float width, float height, float sp) {
        if (width < 1 || height < 1) return;
        paint.setStyle(Paint.Style.FILL);
        paint.setTextSize(Math.min(height * .80f, dp * sp * getResources().getConfiguration().fontScale));
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setColor(LIGHT);
        paint.setShadowLayer(dp * 2, 0, dp, 0xff000000);
        String line = TextUtils.ellipsize(text, paint, width, TextUtils.TruncateAt.END).toString();
        canvas.drawText(line, x + width * .5f, y + (height - paint.ascent() - paint.descent()) * .5f, paint);
        paint.clearShadowLayer();
    }

    private void triangle(Canvas c, float center) {
        path.reset();
        path.moveTo(center - 6, -9);
        path.lineTo(center + 8, 0);
        path.lineTo(center - 6, 9);
        path.close();
        paint.setStyle(Paint.Style.FILL);
        c.drawPath(path, paint);
    }

    private void icon(Canvas c) {
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.9f);
        paint.setColor(LIGHT);
        path.reset();
        switch (action) {
            case EXIT:
                c.drawLine(-7,-7,7,7,paint);
                c.drawLine(-7,7,7,-7,paint);
                break;
            case MOTION:
                if (owner.enabledMotion()) paint.setColor(GOLD);
                for (int i = -2; i <= 2; i++) {
                    float y = (i == 0 ? 9 : Math.abs(i) == 1 ? 6 : 3);
                    c.drawLine(i*4, -y, i*4, y, paint);
                }
                if (!owner.enabledMotion()) c.drawLine(-10,-10,10,10,paint);
                break;
            case LIKE:
                if (owner.favorite()) {
                    paint.setStyle(Paint.Style.FILL);
                    paint.setColor(GOLD);
                }
                path.moveTo(0, 9);
                path.cubicTo(-18,-4,-7,-13,0,-6);
                path.cubicTo(7,-13,18,-4,0,9);
                c.drawPath(path, paint);
                break;
            case TOGGLE:
                paint.setColor(owner.darkCrystal() ? LIGHT : 0xff281606);
                if (owner.playing()) {
                    paint.setStyle(Paint.Style.FILL);
                    c.drawRoundRect(-7,-9,-2,9,1.3f,1.3f,paint);
                    c.drawRoundRect(2,-9,7,9,1.3f,1.3f,paint);
                } else triangle(c, 1);
                break;
            case PREVIOUS:
            case FORWARD:
                if (action == PREVIOUS) c.scale(-1, 1);
                c.drawLine(8, -8, 8, 8, paint);
                triangle(c, -2);
                break;
            case REPEAT:
                if (owner.repeat() != 0) paint.setColor(GOLD);
                for (int i = 0; i < 2; i++) {
                    path.reset();
                    path.moveTo(-9,0);
                    path.quadTo(-9,-6,-4,-6);
                    path.lineTo(8,-6);
                    path.moveTo(5,-9);
                    path.lineTo(8,-6);
                    path.lineTo(5,-3);
                    c.drawPath(path, paint);
                    c.rotate(180);
                }
                if (owner.repeat() == 2) c.drawLine(0,-2,0,2,paint);
                break;
            case SHUFFLE:
                if (owner.shuffle()) paint.setColor(GOLD);
                for (int i = 0; i < 2; i++) {
                    path.reset();
                    path.moveTo(-9,6);
                    path.cubicTo(-1,6,0,-6,8,-6);
                    path.moveTo(5,-9);
                    path.lineTo(8,-6);
                    path.lineTo(5,-3);
                    c.drawPath(path, paint);
                    c.scale(1,-1);
                }
                break;
            default: break;
        }
    }
}
