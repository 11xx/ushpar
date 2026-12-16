package org.ushpar.demo;

import android.app.Activity;
import android.database.ContentObserver;
import android.graphics.Insets;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.WindowInsets;
import android.widget.FrameLayout;

public final class PlayerActivity extends Activity {
    private PlayerView player;
    private boolean resumed;
    private final ContentObserver motion = new ContentObserver(new Handler(Looper.getMainLooper())) {
        @Override public void onChange(boolean selfChange) { updateMotion(); }
    };

    @SuppressWarnings("deprecation") // Android 11–14 require an explicit edge-to-edge request.
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().setDecorFitsSystemWindows(false);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xff060b11);
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            Insets edge = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(edge.left, edge.top, edge.right, edge.bottom);
            return insets;
        });
        player = new PlayerView(this, saved == null ? null : saved.getDoubleArray("demo"),
                getIntent().getBooleanExtra("software", false), getIntent().getBooleanExtra("direct", true),
                !getIntent().hasExtra("direct"));
        root.addView(player);
        setContentView(root);
    }

    private void updateMotion() {
        player.setReduced(Settings.Global.getFloat(getContentResolver(),
                Settings.Global.ANIMATOR_DURATION_SCALE, 1f) <= 0);
    }

    @Override protected void onResume() {
        super.onResume();
        resumed = true;
        getContentResolver().registerContentObserver(Settings.Global.getUriFor(
                Settings.Global.ANIMATOR_DURATION_SCALE), false, motion);
        updateMotion();
        player.setActive(hasWindowFocus());
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (player != null) player.setActive(resumed && focused);
    }

    @Override protected void onPause() {
        resumed = false;
        player.setActive(false);
        getContentResolver().unregisterContentObserver(motion);
        super.onPause();
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putDoubleArray("demo", player.state());
    }

    @Override protected void onDestroy() {
        player.close();
        super.onDestroy();
    }
}
