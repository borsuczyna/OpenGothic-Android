package org.opengothic.app;

/**
 * Gothic 3: the Android port of matixds99/Gothic-3-Android (the submodule g3/, libgothic3.so). It is a Tempest engine of its own,
 * unrelated to OpenGothic (it reads the .pak files of Gothic 3), so it is built as a project of its own and runs in a process of
 * its own (android:process=":g3"): the two engines are never loaded together. The library is loaded by NativeActivity itself (the
 * meta-data android.app.lib_name in the manifest); the port has no JNI_OnLoad, so nothing has to be loaded by hand here.
 * The folder of the game comes in g3path.txt of the files of the application (Gothic3Engine.prepare).
 */
public final class Gothic3GameActivity extends EngineActivity {
    @Override
    protected String engineKey() {
        return "g3";
    }
}
