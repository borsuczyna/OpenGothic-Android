package org.opengothic.app;

import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.speech.tts.Voice;
import android.util.Log;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;

/**
 * The speech synthesizer of the phone (the engine calls it from common/utils/tts.cpp). It is an extra of the mods (mods/tts):
 * init() only remembers the application, the synthesizer is started by start() when a mod asks for it.
 * The voice of a gender: when the voices of the language say it in their names (female / male), such a voice is taken; otherwise the
 * pitch of the only voice tells the gender (higher for a woman, lower for a man).
 */
public final class Tts {
    private static final String TAG = "OpenGothicTts";
    private static volatile TextToSpeech tts;
    private static volatile Context appContext;
    private static volatile boolean ready;
    private static volatile boolean speaking;
    private static volatile int utterance;
    private static volatile Voice maleVoice;
    private static volatile Voice femaleVoice;
    private static volatile boolean voiceByName;
    private static volatile int currentGender = -1;

    private Tts() {
    }

    static void init(Context context) {
        appContext = context.getApplicationContext();
    }

    /** Starts the synthesizer (once). The first lines are not read until it is ready, see isReady(). */
    public static synchronized void start() {
        if (tts != null || appContext == null)
            return;
        try {
            tts = new TextToSpeech(appContext, status -> {
                if (status != TextToSpeech.SUCCESS) {
                    Log.w(TAG, "the speech synthesizer did not start: " + status);
                    return;
                }
                final TextToSpeech t = tts;
                if (t == null)
                    return;
                Locale loc = new Locale("pl", "PL");
                int r = t.setLanguage(loc);
                if (r == TextToSpeech.LANG_MISSING_DATA || r == TextToSpeech.LANG_NOT_SUPPORTED) {
                    Log.w(TAG, "no Polish voice, the language of the phone is used");
                    t.setLanguage(Locale.getDefault());
                }
                pickVoices(t);
                t.setOnUtteranceProgressListener(new UtteranceProgressListener() {
                    @Override public void onStart(String id) { }

                    @Override public void onDone(String id) {
                        if (String.valueOf(utterance).equals(id))
                            speaking = false;
                    }

                    @Override public void onError(String id) {
                        if (String.valueOf(utterance).equals(id))
                            speaking = false;
                    }

                    @Override public void onStop(String id, boolean interrupted) {
                        if (String.valueOf(utterance).equals(id))
                            speaking = false;
                    }
                });
                ready = true;
                Log.i(TAG, "ready, voices by names: " + voiceByName);
            });
        } catch (RuntimeException e) {
            Log.w(TAG, "the speech synthesizer is not available: " + e);
        }
    }

    private static void pickVoices(TextToSpeech t) {
        voiceByName = false;
        maleVoice = null;
        femaleVoice = null;
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.LOLLIPOP)
            return;
        try {
            final Locale lang = t.getLanguage();
            final List<Voice> list = new ArrayList<>();
            if (t.getVoices() != null) {
                for (Voice v : t.getVoices()) {
                    if (lang != null && v.getLocale() != null && lang.getLanguage().equals(v.getLocale().getLanguage())
                            && !v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED))
                        list.add(v);
                }
            }
            // an offline voice first
            Collections.sort(list, new Comparator<Voice>() {
                @Override public int compare(Voice a, Voice b) {
                    return Boolean.compare(a.isNetworkConnectionRequired(), b.isNetworkConnectionRequired());
                }
            });
            for (Voice v : list) {
                final String n = v.getName().toLowerCase(Locale.ROOT);
                if (femaleVoice == null && (n.contains("female") || n.contains("woman")))
                    femaleVoice = v;
                else if (maleVoice == null && n.contains("male") && !n.contains("female"))
                    maleVoice = v;
            }
            voiceByName = femaleVoice != null && maleVoice != null;
        } catch (RuntimeException e) {
            Log.w(TAG, "the voices cannot be listed: " + e);
        }
    }

    /**
     * @param female 1 - a woman, 0 - a man
     * @param pitch  1.0 is the normal one, the character of the speaker (a deeper or a higher voice)
     * @param rate   1.0 is the normal speed
     * @return true when the line is being read
     */
    public static boolean speak(String text, int female, float pitch, float rate) {
        if (tts == null)
            start();
        final TextToSpeech t = tts;
        if (t == null || !ready || text == null || text.isEmpty())
            return false;
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP && voiceByName) {
                final Voice v = female != 0 ? femaleVoice : maleVoice;
                if (v != null && currentGender != female) {
                    t.setVoice(v);
                    currentGender = female;
                }
            }
            // the gender: by the name of the voice when it is known, otherwise by the pitch
            final float shift = voiceByName ? 1.f : (female != 0 ? 1.28f : 0.82f);
            t.setPitch(Math.max(0.5f, Math.min(2.0f, pitch * shift)));
            t.setSpeechRate(Math.max(0.5f, Math.min(2.5f, rate)));
            final int id = ++utterance;
            final Bundle params = new Bundle();
            speaking = true;
            final int r = t.speak(text, TextToSpeech.QUEUE_FLUSH, params, String.valueOf(id));
            if (r != TextToSpeech.SUCCESS) {
                speaking = false;
                return false;
            }
            return true;
        } catch (RuntimeException e) {
            speaking = false;
            return false;
        }
    }

    public static void stop() {
        final TextToSpeech t = tts;
        speaking = false;
        if (t == null || !ready)
            return;
        try {
            t.stop();
        } catch (RuntimeException ignored) {
        }
    }

    public static boolean isSpeaking() {
        return speaking;
    }

    public static boolean isReady() {
        return ready;
    }
}
