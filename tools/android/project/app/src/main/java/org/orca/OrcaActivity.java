package org.orca;

import android.app.NativeActivity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.text.InputType;
import android.util.Base64;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import androidx.browser.customtabs.CustomTabsIntent;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * NativeActivity with the few services the engine needs from Java: soft
 * keyboard text, links the app is opened with, browser sign-in pages, window
 * insets and Keystore-encrypted credentials. The engine runs on its own thread
 * (android_main); native callbacks only copy data into its queues.
 */
public class OrcaActivity extends NativeActivity {
    static { System.loadLibrary("main"); }

    static native void nativeText(String text);
    static native void nativeKey(int keyCode);
    static native void nativeIME(int operation, String text, int cursor);
    static native void nativeDeleteSurrounding(int before, int after, boolean codePoints);
    static native void nativeUrl(String url);
    static native void nativeInsets(float left, float top, float right, float bottom, float keyboard);

    private InputView input;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        input = new InputView(this);
        addContentView(input, new ViewGroup.LayoutParams(1, 1));
        View decor = getWindow().getDecorView();
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            reportInsets(insets);
            return view.onApplyWindowInsets(insets);
        });
        deliver(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        deliver(intent);
    }

    /**
     * Hardware keyboard text. The engine's input queue takes editing and
     * navigation keys and declines printable ones, which arrive here.
     */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int c = event.getUnicodeChar();
        boolean text = c != 0 && (c & KeyCharacterMap.COMBINING_ACCENT) == 0 && !Character.isISOControl(c)
            && !event.isCtrlPressed() && !event.isMetaPressed();
        if (!text) return super.dispatchKeyEvent(event);
        if (event.getAction() == KeyEvent.ACTION_DOWN) nativeText(new String(Character.toChars(c)));
        return true;
    }

    private static void deliver(Intent intent) {
        Uri data = intent != null ? intent.getData() : null;
        if (data != null) nativeUrl(data.toString());
    }

    private void reportInsets(WindowInsets insets) {
        float density = getResources().getDisplayMetrics().density;
        float left, top, right, bottom, keyboard;
        if (Build.VERSION.SDK_INT >= 30) {
            android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            android.graphics.Insets ime = insets.getInsets(WindowInsets.Type.ime());
            left = bars.left; top = bars.top; right = bars.right; bottom = bars.bottom;
            keyboard = Math.max(0, ime.bottom - bars.bottom);
        } else {
            left = insets.getSystemWindowInsetLeft(); top = insets.getSystemWindowInsetTop();
            right = insets.getSystemWindowInsetRight(); bottom = insets.getStableInsetBottom();
            keyboard = Math.max(0, insets.getSystemWindowInsetBottom() - bottom);
        }
        nativeInsets(left / density, top / density, right / density, bottom / density, keyboard / density);
    }

    // ── called from the engine thread ──────────────────────────────────

    public void showKeyboard(boolean visible, int type) {
        runOnUiThread(() -> {
            InputMethodManager manager = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
            input.clearCompositionLocally();
            if (visible) {
                input.setType(type);
                input.requestFocus();
                manager.restartInput(input);
                manager.showSoftInput(input, 0);
            } else {
                manager.hideSoftInputFromWindow(input.getWindowToken(), 0);
                input.clearFocus();
            }
        });
    }

    /**
     * The engine draws behind the system bars: their icons are dark over a
     * light screen background and light over a dark one.
     */
    public void setLightBackground(boolean light) {
        runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT >= 30) {
                int bars = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
                WindowInsetsController controller = getWindow().getInsetsController();
                if (controller != null) controller.setSystemBarsAppearance(light ? bars : 0, bars);
            } else {
                View decor = getWindow().getDecorView();
                int bars = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
                int flags = decor.getSystemUiVisibility();
                decor.setSystemUiVisibility(light ? flags | bars : flags & ~bars);
            }
        });
    }

    /**
     * Opens a sign-in page in a Custom Tab, or the default browser. Returns
     * false when no app can show the page, so the engine reports it instead
     * of waiting for a callback that cannot come.
     */
    public boolean openUrl(String url) {
        Uri uri = Uri.parse(url);
        if (!"https".equals(uri.getScheme())) return false;
        Intent browser = new Intent(Intent.ACTION_VIEW, uri).addCategory(Intent.CATEGORY_BROWSABLE);
        if (browser.resolveActivity(getPackageManager()) == null) return false;
        runOnUiThread(() -> {
            try {
                new CustomTabsIntent.Builder().setShowTitle(true).build().launchUrl(this, uri);
            } catch (RuntimeException noCustomTabs) {
                try { startActivity(browser); } catch (ActivityNotFoundException removed) { /* browser went away */ }
            }
        });
        return true;
    }

    // Credentials: AES-GCM with a non-exportable Keystore key; ciphertext in private preferences.
    private static final String KEY_ALIAS = "orca.credentials";

    private SharedPreferences store() { return getSharedPreferences("orca-credentials", MODE_PRIVATE); }

    private static String name(byte[] key) { return Base64.encodeToString(key, Base64.NO_WRAP | Base64.URL_SAFE); }

    private static SecretKey secret() throws Exception {
        KeyStore keys = KeyStore.getInstance("AndroidKeyStore");
        keys.load(null);
        if (keys.containsAlias(KEY_ALIAS)) return ((KeyStore.SecretKeyEntry) keys.getEntry(KEY_ALIAS, null)).getSecretKey();
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(KEY_ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256).build());
        return generator.generateKey();
    }

    public byte[] credentialGet(byte[] key) throws Exception {
        String stored = store().getString(name(key), null);
        if (stored == null) return null;
        byte[] data = Base64.decode(stored, Base64.NO_WRAP);
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.DECRYPT_MODE, secret(), new GCMParameterSpec(128, data, 0, 12));
        return cipher.doFinal(data, 12, data.length - 12);
    }

    public boolean credentialSet(byte[] key, byte[] value) throws Exception {
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.ENCRYPT_MODE, secret());
        byte[] iv = cipher.getIV(), sealed = cipher.doFinal(value);
        byte[] data = ByteBuffer.allocate(iv.length + sealed.length).put(iv).put(sealed).array();
        Arrays.fill(value, (byte) 0);
        return store().edit().putString(name(key), Base64.encodeToString(data, Base64.NO_WRAP)).commit();
    }

    public boolean credentialDelete(byte[] key) {
        return store().edit().remove(name(key)).commit();
    }

    /** A one-pixel view that owns the IME connection and forwards marked text. */
    static final class InputView extends View {
        private static final int IME_UPDATE = 0;
        private static final int IME_COMMIT = 1;
        private static final int IME_CANCEL = 2;
        private int type;
        private Runnable discardComposition;

        InputView(Context context) {
            super(context);
            setFocusable(true);
            setFocusableInTouchMode(true);
        }

        void setType(int type) { this.type = type; }

        void clearCompositionLocally() {
            Runnable discard = discardComposition;
            discardComposition = null;
            if (discard != null) discard.run();
        }

        @Override public boolean onCheckIsTextEditor() { return true; }

        @Override
        public InputConnection onCreateInputConnection(EditorInfo info) {
            switch (type) {
                case 1: info.inputType = InputType.TYPE_CLASS_NUMBER; break;
                case 2: info.inputType = InputType.TYPE_CLASS_PHONE; break;
                case 3: info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS; break;
                case 4: info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI; break;
                case 5: info.inputType = InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL; break;
                case 6: info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD; break;
                default: info.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES; break;
            }
            info.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_ACTION_DONE;
            return new BaseInputConnection(this, false) {
                private String composing = "";
                private int composingCursor;

                private int cursorCodePoint(String text, int newCursorPosition) {
                    int count = text.codePointCount(0, text.length());
                    int cursor = newCursorPosition > 0 ? count + newCursorPosition - 1 : newCursorPosition;
                    return Math.max(0, Math.min(count, cursor));
                }

                private int byteOffsetAtCodePoint(String text, int cursor) {
                    cursor = Math.max(0, Math.min(text.codePointCount(0, text.length()), cursor));
                    int utf16 = text.offsetByCodePoints(0, cursor);
                    return text.substring(0, utf16).getBytes(StandardCharsets.UTF_8).length;
                }

                private void clearMarkedText(boolean cancel) {
                    if (cancel && !composing.isEmpty()) nativeIME(IME_CANCEL, null, -1);
                    composing = "";
                    composingCursor = 0;
                    InputView.this.discardComposition = null;
                }

                private void updateDiscardHook() {
                    InputView.this.discardComposition = composing.isEmpty()
                            ? null : () -> clearMarkedText(false);
                }

                @Override public boolean setComposingText(CharSequence text, int position) {
                    composing = text == null ? "" : text.toString();
                    composingCursor = text == null ? 0 : cursorCodePoint(composing, position);
                    nativeIME(IME_UPDATE, composing, text == null ? -1 : byteOffsetAtCodePoint(composing, composingCursor));
                    updateDiscardHook();
                    return true;
                }

                @Override public boolean commitText(CharSequence text, int position) {
                    String committed = text == null ? null : text.toString();
                    nativeIME(IME_COMMIT, committed, committed == null ? -1
                            : byteOffsetAtCodePoint(committed, cursorCodePoint(committed, position)));
                    clearMarkedText(false);
                    return true;
                }

                @Override public boolean finishComposingText() {
                    if (!composing.isEmpty()) nativeIME(IME_COMMIT, null, -1);
                    clearMarkedText(false);
                    return true;
                }

                @Override public void closeConnection() {
                    clearMarkedText(true);
                    super.closeConnection();
                }

                @Override
                public boolean deleteSurroundingText(int before, int after) {
                    if (!composing.isEmpty()) {
                        int cursor16 = composing.offsetByCodePoints(0, composingCursor);
                        int start16 = Math.max(0, cursor16 - before);
                        int end16 = Math.min(composing.length(), cursor16 + after);
                        // The API lengths are UTF-16 code units. Expand a
                        // range that bisects a surrogate pair to the full
                        // code point before converting back to a cursor.
                        if (start16 > 0 && start16 < composing.length() &&
                                Character.isLowSurrogate(composing.charAt(start16))) start16--;
                        if (end16 > 0 && end16 < composing.length() &&
                                Character.isHighSurrogate(composing.charAt(end16 - 1))) end16++;
                        composing = composing.substring(0, start16) + composing.substring(end16);
                        composingCursor = composing.codePointCount(0, start16);
                        nativeIME(IME_UPDATE, composing, byteOffsetAtCodePoint(composing, composingCursor));
                        updateDiscardHook();
                        return true;
                    }
                    nativeDeleteSurrounding(before, after, false);
                    return true;
                }

                @Override
                public boolean deleteSurroundingTextInCodePoints(int before, int after) {
                    if (!composing.isEmpty()) {
                        int count = composing.codePointCount(0, composing.length());
                        int start = Math.max(0, composingCursor - before);
                        int end = Math.min(count, composingCursor + after);
                        int start16 = composing.offsetByCodePoints(0, start);
                        int end16 = composing.offsetByCodePoints(0, end);
                        composing = composing.substring(0, start16) + composing.substring(end16);
                        composingCursor = start;
                        nativeIME(IME_UPDATE, composing, byteOffsetAtCodePoint(composing, composingCursor));
                        updateDiscardHook();
                    } else nativeDeleteSurrounding(before, after, true);
                    return true;
                }

                @Override
                public boolean sendKeyEvent(KeyEvent event) {
                    if (event.getAction() != KeyEvent.ACTION_DOWN) return true;
                    int code = event.getKeyCode();
                    if (code == KeyEvent.KEYCODE_DEL && !composing.isEmpty()) deleteSurroundingText(1, 0);
                    else if (code == KeyEvent.KEYCODE_FORWARD_DEL && !composing.isEmpty()) deleteSurroundingText(0, 1);
                    else if (code == KeyEvent.KEYCODE_ENTER) {
                        if (!composing.isEmpty()) nativeIME(IME_COMMIT, null, -1);
                        clearMarkedText(false);
                        nativeKey(code);
                    } else if (code == KeyEvent.KEYCODE_DEL || code == KeyEvent.KEYCODE_FORWARD_DEL) nativeKey(code);
                    else if (event.getUnicodeChar() != 0) nativeText(new String(Character.toChars(event.getUnicodeChar())));
                    return true;
                }

                @Override
                public boolean performEditorAction(int action) {
                    if (!composing.isEmpty()) nativeIME(IME_COMMIT, null, -1);
                    clearMarkedText(false);
                    nativeKey(KeyEvent.KEYCODE_ENTER);
                    return true;
                }
            };
        }
    }
}
