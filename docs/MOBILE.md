# Games on phones

A game made with the engine also builds for Android and iOS, from the same sources. SDL starts it, and the GPU is used
through Vulkan on Android and Metal on iOS.

| | Android | iOS |
|---|---|---|
| Needs | Android 8.0 with Vulkan 1.0 | iOS 16 |
| Made with | Android SDK, on Linux, macOS or Windows | Xcode, on macOS |
| In CI | an APK of the sandbox and one of a new game | the sandbox, without a signature |
| Tried on | the emulator | nothing yet |

## Android

1. Install [Android Studio](https://developer.android.com/studio), which brings the SDK, or only its
   [command-line tools](https://developer.android.com/studio#command-line-tools-only) and Java 17. Set `ANDROID_HOME` to the
   folder of the SDK. Gradle downloads what else it needs (the NDK, about 2 GB), once you have accepted the licenses:
   `sdkmanager --licenses`.
2. CMake 3.25 or newer and Ninja: those of the system, or `sdkmanager "cmake;3.31.6"`.
3. On the phone, turn on
   [USB debugging](https://developer.android.com/studio/debug/dev-options), and connect it to the computer.

Then, in the folder of the game:

```bash
mge android                     # Once: writes android/, a Gradle project
cd android
./gradlew installDebug          # Builds the game and installs it on the phone
adb logcat -s mge               # What it logs
```

`./gradlew assembleDebug` only makes the file, `app/build/outputs/apk/debug/app-debug.apk`, which can be sent to a phone and
opened there. The folder can also be opened with Android Studio, which debugs C++ too.

For the examples of the engine, in its own folder: `mge android --target last_train`.

`android/` is yours: change it and commit it. What a game usually changes is in `gradle.properties` (name, id, version, kinds of
processor) and in `app/src/main/`: the icon in `res/`, the permissions in `AndroidManifest.xml` (a game in a network needs
`INTERNET`).

| Property | |
|---|---|
| `mge.target` | the name in `mge_add_game()` |
| `mge.id` | the id of the app; it can't change once it is published |
| `mge.title` | the name under the icon |
| `mge.abis` | `arm64-v8a` is for all phones of the last years; `x86_64`, for the emulator |
| `mge.engine` | a folder with the engine, instead of the version that the game downloads |
| `mge.cmake` | options for CMake, such as `-DMGE_VIDEO=OFF` |

A debug build is as optimized as a final one, but signed with a key of your computer. For a store, make a
[key of your own](https://developer.android.com/studio/publish/app-signing), add it to `app/build.gradle` and use
`./gradlew bundleRelease`.

### Environment variables

Those of the engine (`MGE_CAPTURE`, `MGE_REPLAY`…) can be given to a debug build:

```bash
ID=com.example.my_game
adb shell am start -n $ID/org.mge.GameActivity --es MGE_CAPTURE 90:/data/data/$ID/files/shots
adb exec-out run-as $ID cat files/shots/frame_90.png > shot.png
```

## iOS

On a Mac with Xcode and `brew install cmake glslang spirv-cross`:

```bash
cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
open build-ios/*.xcodeproj
```

In Xcode, choose the game, your team in "Signing & Capabilities" and the iPhone, and run it. **This hasn't been tried on a phone**: only that it
compiles. In the simulator a game starts, but can't draw: SDL's GPU API doesn't support it.

## What changes for a game

- **Fingers**. The first one is also the mouse, so menus work as they are. For a game that is played with a gamepad,
  `ui::TouchGamepad` draws one on the screen, and its sticks and buttons go through the same actions (`templates/3d` and
  the sandbox use it). For anything else there are `ui.touchStick`, `ui.touchButton` and `Gestures`
  ([ui](../src/mge/ui/README.md), [core](../src/mge/core/README.md)).
- **The size of things**. The screen has two to four pixels per unit: `ui.setScale(frame->displayScale)`. The notch and the
  round corners: `platform->safeArea()`, for `ui.begin`.
- **Orientation**. The window fills the screen, lying down if `config.width >= config.height` and upright otherwise.
- **Files**. The loaders read `assets/` from inside the app, by the same paths. Only `readAssetFile` can: `std::ifstream`
  doesn't find them. What the game saves goes in `userDataPath()`.
- **Leaving**. When the player goes to another app, the game stops inside of the next frame, and the system may close it without
  another word: save in `platform->setBackgroundCallback`. On the way back, that long pause isn't in `dt`
  (`ApplicationConfig::maxFrameTime`).
- **The back button** of Android is `Key::Escape`.
- **The GPU**. Some phones can't clamp depth, filter anisotropically or draw a `GpuScene`; the engine does without
  (`GpuDevice::fullFeatures()`; `MGE_GPU_MINIMAL=1` does the same on a computer). BC7 textures are decompressed to 4 times
  their size on phones: pack with `mge pack --compress-textures --texture-format astc`. The pixels of a phone are many for its
  GPU: `PostSettings::renderScale` 0.5 to 0.7 is a good start, and shadows, SSAO and volumetric fog are the first to turn off.
- **What isn't there**: hot reload, crash reports with a stack (Android writes its own, in `adb logcat -b crash`), Steam.
