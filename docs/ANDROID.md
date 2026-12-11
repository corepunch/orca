# Android

ORCA builds an Android app as one native library, `libmain.so`, linked
statically like the iOS app, plus a small Java activity
(`org.orca.OrcaActivity`, a `NativeActivity`). Gradle packages the library, the
`share/` runtime and the chosen project into an APK.

## Requirements

- Android NDK (r26 or later), with `ANDROID_NDK_HOME` set.
- Android SDK with platform 35, `ANDROID_HOME` set, Java 17 and Gradle 8.
- CMake, Git and curl, for the pinned dependencies.
- A host `make modules` (code generation runs on the build machine).

## Build

```sh
make modules
make chat-android                          # arm64-v8a debug APK
make chat-android ABIS="arm64-v8a x86_64"   # device and emulator
make octopus-android APPLICATION_ID=org.example.octopus
adb install -r tools/android/project/app/build/outputs/apk/debug/app-debug.apk
```

`tools/android/dependencies.py` builds mbedTLS 3.6.2 and curl 8.10.1 from
SHA256-verified archives, and libxml2 2.13.5 comes from the `libs/libxml2` submodule.
curl trusts Android's system CA directory. Lua and LZ4 come from the
submodules. Outputs are cached under `build/android/<abi>/`.

`tools/android/package.py` stages the assets and writes `AndroidManifest.xml`:
the launcher activity and one `VIEW` intent filter per `URLSchemes` entry in
`package.lua`, so sign-in links open the app. External `ProjectReferences` are
packaged alongside the project, as in iOS bundles.

## Smoke test

With an emulator or device attached, `tools/android/smoke-test.sh` installs an
APK, checks that the app starts and stays up, then opens the project's
`URLSchemes` link with a declined Google sign-in
(`...://oauth?provider=google&error=access_denied`). The link must reach Lua
through the intent filter, JNI and `orca.signin`. Chat logs
`Chat sign-in failed: provider_failed` without contacting Appwrite.

```sh
tools/android/smoke-test.sh tools/android/project/app/build/outputs/apk/debug/app-debug.apk \
    org.orca.chat apps/chat build/android/smoke
```

Screenshots and `logcat.txt` are written to the output directory.

## Local emulator

On an Apple-silicon Mac use an arm64-v8a system image; the default
`make chat-android` ABI matches it.

```sh
sdkmanager 'platform-tools' 'platforms;android-35' 'build-tools;35.0.0' \
    'ndk;27.2.12479018' 'emulator' 'system-images;android-35;google_apis;arm64-v8a'
avdmanager create avd -n Orca_Chat_API_35 -d pixel_7 \
    -k 'system-images;android-35;google_apis;arm64-v8a'
emulator -avd Orca_Chat_API_35
```

- `avdmanager` creates the device with `hw.keyboard=no`, which drops the host
  keyboard. Set `hw.keyboard=yes` in `~/.android/avd/<name>.avd/config.ini`
  and restart the emulator.
- The emulator's touchscreen reports stylus support, so Gboard shows a small
  floating toolbar instead of the keyboard. Turn handwriting off once per
  device: `adb shell settings put secure stylus_handwriting_enabled 0`.
- Close the emulator from its window. A killed emulator can lose recent
  installs, and unsent crash dumps make the next launch wait at a consent
  dialog before booting.
- Gradle cannot lock its caches on a network volume. For a checkout on one,
  build with a local `BUILD_DIR` and run Gradle on a local copy of
  `tools/android/project`.

## GitHub Actions

`.github/workflows/android.yml` builds a debug APK with arm64-v8a and x86_64
engines and uploads it as `orca-<project>-android`. It runs on pushes to
`main` that change the Android port, and by hand (Actions → Android → Run
workflow), where `project` picks any `apps/<name>` with a `package.lua`
(default `chat`). For Chat it then runs the smoke test on an API 34 x86_64
emulator and uploads the results as `orca-chat-android-smoke`.

## Runtime

- `android_main` (`source/android/android_main.c`) unpacks the bundled files to
  private storage once per build, using the generated `orca-files.txt`, then runs
  the same blocking `Application` loop as the desktop.
- The platform backend (`libs/platform/android`) drives `ALooper`, creates the
  EGL/GLES 3 surface with the window and keeps the GL context across
  backgrounding. Sizes are density-independent points.
- The soft keyboard follows the focused `Input` and its `Type` (number, phone,
  email, URL, password). A one-pixel Java view owns the IME connection and
  sends composed text as it changes. Printable keys from a hardware keyboard
  reach the focused `Input` through the activity's `dispatchKeyEvent`.
- Window insets set `Screen.SafeArea*` and `KeyboardInsetBottom`, as on iOS.
  They apply to `ResizeMode="CanResize"` screens only, so an app's root screen
  must use it on Android as on iOS. A fixed-size screen is scaled to fit the
  window: touches then miss what is drawn and the top of the window is clipped.
- `orca.credentials` stores values AES-GCM encrypted with a non-exportable
  Android Keystore key.
- `orca.signin.open` shows the page in a Custom Tab; the provider's redirect to
  the app's scheme, or an emailed link, returns through the intent filter. It
  fails, rather than waiting, when no browser can open the page.
- stdout and stderr (Lua `print`, Chat error reports) are forwarded to logcat
  under the `orca` tag: `adb logcat -s orca`.

## Not yet on Android

Photo picking and processing (`orca.media`) and push notifications report
unsupported. File monitoring is off, as on iOS.
