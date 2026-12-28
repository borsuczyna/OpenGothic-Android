package org.opengothic.app;

import android.app.Activity;
import android.os.Build;
import android.view.View;

import java.lang.ref.WeakReference;

/**
 * A mouse in the game (Bluetooth, USB, Samsung DeX): while the hero is played the system hides the pointer and gives only the moves
 * of the mouse, so the camera is not stopped by the edge of the screen. In the menus the pointer is back.
 * Called from the native engine (common/utils/pointercapture.cpp), which reads the events from its input queue.
 */
public final class PointerCapture {
    private static WeakReference<Activity> activity = new WeakReference<>(null);
    private static boolean wanted;   // only on the main thread

    private PointerCapture() {
    }

    static void init(Activity a) {
        activity = new WeakReference<>(a);
        wanted = false;
    }

    /** Any thread. */
    public static void set(boolean on) {
        final Activity a = activity.get();
        if (a == null)
            return;
        a.runOnUiThread(() -> {
            wanted = on;
            apply(a);
        });
    }

    /** The system takes the capture away together with the focus: it is asked for again when the focus is back. */
    static void focusChanged(Activity a, boolean focused) {
        if (focused && wanted)
            apply(a);
    }

    private static void apply(Activity a) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O)
            return;   // the camera follows the pointer then, see Controller::onMouse
        final View view = a.getWindow().getDecorView();
        if (!wanted)
            view.releasePointerCapture();
        else if (a.hasWindowFocus())
            view.requestPointerCapture();
    }
}
