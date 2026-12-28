package org.opengothic.app;

import android.view.InputDevice;
import android.view.KeyEvent;

/**
 * Is a gamepad connected (Bluetooth, USB, or the built-in one of a handheld): the engine hides the touch controls then.
 * Called from the native engine (common/utils/paddevice.cpp) every second or two.
 */
public final class PadDevice {
    private PadDevice() {
    }

    public static boolean connected() {
        for (int id : InputDevice.getDeviceIds()) {
            final InputDevice d = InputDevice.getDevice(id);
            // some phones have a device of their own (a fingerprint reader) that says it is a gamepad: a real one has sticks and the button A
            if (d != null && !d.isVirtual() && has(d, InputDevice.SOURCE_GAMEPAD) && has(d, InputDevice.SOURCE_JOYSTICK)
                    && d.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0])
                return true;
        }
        return false;
    }

    private static boolean has(InputDevice d, int source) {
        return (d.getSources() & source) == source;
    }
}
