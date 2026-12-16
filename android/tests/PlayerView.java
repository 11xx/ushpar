package org.ushpar.demo;

import java.nio.ByteBuffer;
import java.util.Arrays;

import static org.ushpar.demo.Native.*;

/** Headless receiver for the JNI geometry and player-intent contract. */
final class PlayerView {
    private String title, first;
    private float centerX, centerY, lightX, lightY, lightSize;
    private int lightSlot = -1;

    void place(int action, int slot, String label, float x, float y, float w, float h) {
        if (action == HERO) title = label;
        if (action == COVER && slot == 1) first = label;
        if (action == ADJUST) {
            assert lightSlot < 0 && "Studio light".equals(label);
            lightSlot = slot;
            lightX = x + w*.5f;
            lightY = y + h*.5f;
            lightSize = Math.max(w, h);
        }
        if (action == TOGGLE) {
            centerX = x + w*.5f;
            centerY = y + h*.5f;
        }
    }

    private void light(long model, long renderer, ByteBuffer frame, int width, int expected) {
        assert lightSlot >= 0 && preview(model, ADJUST) == .5;
        assert apply(model, ADJUST, lightSlot + 1, 0, .25) == 0;
        assert apply(model, ADJUST, lightSlot, 0, .25) == ADJUST;
        capture(model, renderer);
        ByteBuffer adjusted = ByteBuffer.allocateDirect(frame.capacity());
        assert render(renderer, adjusted, false) == expected;
        int changes = 0;
        for (int i = 0; i < frame.capacity()/4; i++) {
            if (Math.abs(i % width - lightX) <= lightSize && Math.abs(i / width - lightY) <= lightSize) continue;
            if (frame.getInt(i*4) != adjusted.getInt(i*4)) changes++;
        }
        assert changes > 0;
        System.out.println("Studio light changed " + changes + " pixels outside the dial on backend " + expected);
        double elapsed = preview(model, SEEK);
        assert touch(model, DOWN, 9, lightX, lightY) == 0;
        assert touch(model, MOVE_POINTER, 9, lightX, lightY - 12) == ADJUST;
        assert touch(model, UP, 9, lightX, lightY - 12) == 0;
        assert preview(model, SEEK) == elapsed && preview(model, ADJUST) > .25;
        assert apply(model, ADJUST, lightSlot, 0, .75) == ADJUST;
    }

    private void exercise(boolean software, int expected) {
        long model = open(null), renderer = painter(software, false);
        assert model != 0 && renderer != 0;
        final int width = 240, height = 480;
        double[] state = new double[STATE_SIZE];
        ByteBuffer frame = ByteBuffer.allocateDirect(width*height*4);
        ByteBuffer atlas = ByteBuffer.allocateDirect(artSide()*artSide()*6*4);
        String[] names = designs();
        assert names.length == 4;
        for (int i = 0; i < names.length; i++) {
            assert !names[i].isEmpty();
            int action = apply(model, SWITCH, 0, 0, i);
            assert action == SWITCH;
            lightSlot = -1;
            layout(model, width, height, .7f, false, this);
            assert (lightSlot >= 0) == (i == GROOVE);
            assert title != null && first != null && centerX > 0 && centerY > 0;
            save(model, state);
            assert state[DESIGN] == i;
            capture(model, renderer);
            assert render(renderer, ByteBuffer.allocateDirect(8), false) == 0;
            assert render(renderer, frame, true) == CPU;
            int result = render(renderer, frame, false);
            assert result == expected : result;
            for (int j = 3; j < frame.capacity(); j += 4) assert frame.get(j) == (byte)255;
            if (i == GROOVE) light(model, renderer, frame, width, expected);
        }
        float tier = .5f;
        for (int i = 0; i < 420; i++) tier = quality(model, i*33.333, 5, false, 0, 30);
        assert tier == 1f;
        assert quality(model, 14000, 5, false, 3, 120) == .5f;
        long revision = artwork(renderer, 0, atlas);
        assert revision > 0;
        assert artwork(renderer, revision, atlas) == revision;
        assert touch(model, DOWN, 8, centerX, centerY) == 0;
        assert touch(model, UP, 8, centerX, centerY) == TOGGLE;
        save(model, state);
        assert state[PLAYING] == 0;
        assert apply(model, PLAY, 1, 0, 0) == PLAY;
        String following = first;
        layout(model, height, width, .7f, true, this);
        assert following.equals(title);
        assert !step(model, .02);
        capture(model, renderer);
        save(model, state);
        close(model);
        assert render(renderer, frame, false) == expected;
        assert artwork(renderer, revision, atlas) != revision;
        release(renderer);
        long restored = open(state);
        double[] copy = new double[STATE_SIZE];
        save(restored, copy);
        assert Arrays.equals(state, copy);
        assert apply(restored, SWITCH, 0, 0, GROOVE) == SWITCH;
        layout(restored, height, width, .7f, true, this);
        assert preview(restored, ADJUST) == .75;
        close(restored);
        long transport = open(Arrays.copyOf(state, STATE_SIZE - 1));
        save(transport, copy);
        assert Arrays.equals(state, 0, STATE_SIZE - 1, copy, 0, STATE_SIZE - 1);
        assert preview(transport, ADJUST) == .5;
        close(transport);
    }

    private void presentation(boolean available) {
        long model = open(null), renderer = painter(false, false);
        assert model != 0 && renderer != 0;
        ByteBuffer pixels = ByteBuffer.allocateDirect(240*480*4);
        layout(model, 240, 480, .7f, false, this);
        capture(model, renderer);
        cancel(renderer);
        assert present(renderer, null) == 0;
        capture(model, renderer);
        if (available) {
            assert present(renderer, null) == DIRECT;
            assert apply(model, FORWARD, 0, 0, 0) == FORWARD;
            layout(model, 480, 240, .7f, false, this);
            capture(model, renderer);
            assert present(renderer, null) == DIRECT;
            detach(renderer);
            assert present(renderer, null) == DIRECT;
            assert render(renderer, pixels, false) == BITMAP;
            assert present(renderer, null) == DIRECT;
        } else {
            assert present(renderer, null) == 0;
            assert render(renderer, pixels, false) == CPU;
        }
        detach(renderer);
        detach(renderer);
        close(model);
        release(renderer);
    }

    public static void main(String[] args) {
        if (!PlayerView.class.desiredAssertionStatus()) throw new IllegalStateException("Assertions required");
        if (args.length > 0 && "--present".equals(args[0])) {
            new PlayerView().presentation(true);
        } else {
            if (args.length == 0) new PlayerView().presentation(false);
            new PlayerView().exercise(false, args.length == 0 ? CPU : BITMAP);
            new PlayerView().exercise(true, CPU);
        }
        System.out.println("JNI player checks passed");
    }
}
