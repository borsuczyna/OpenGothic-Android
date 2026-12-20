package org.opengothic.app;

/**
 * Gothic II with the mod New Balance: the engine of its author (the submodule nb/, libGothic2NotrNB.so). It changes the engine in
 * many places, so it is built on its own and runs in a process of its own (android:process=":nb").
 */
public final class NbGameActivity extends EngineActivity {
    static {
        // NativeActivity does not call JNI_OnLoad, the engine needs it to reach Haptics and Tts
        System.loadLibrary("Gothic2NotrNB");
    }

    @Override
    protected String engineKey() {
        return "nb";
    }
}
