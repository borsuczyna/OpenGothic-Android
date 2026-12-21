package org.opengothic.app;

/** OpenGothic (libGothic2Notr.so): Gothic, Gothic II, the Chronicles of Myrtana and the mods. */
public final class GameActivity extends EngineActivity {
    static {
        // NativeActivity does not call JNI_OnLoad, the engine needs it to reach Haptics
        System.loadLibrary("Gothic2Notr");
    }

    @Override
    protected String engineKey() {
        return "og";
    }
}
