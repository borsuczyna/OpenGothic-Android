package org.opengothic.app;

import android.os.Bundle;

/** OpenGothic (libGothic2Notr.so): Gothic, Gothic II, the Chronicles of Myrtana and the mods. */
public final class GameActivity extends EngineActivity {
    static {
        // NativeActivity does not call JNI_OnLoad, the engine needs it to reach Haptics
        System.loadLibrary("Gothic2Notr");
    }

    @Override
    public void onCreate(Bundle state) {
        PointerCapture.init(this);   // before the engine starts its thread
        super.onCreate(state);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        PointerCapture.focusChanged(this, focused);
    }

    @Override
    protected String engineKey() {
        return "og";
    }
}
