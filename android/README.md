# Ushpar player on Android

The app presents the four built-in player documents with a six-track demo queue. Playback advances a local clock. Deterministic spectrum samples drive the viscous wave solver. The volume control edits the simulated level. The demo requests no permissions and plays no audio.

## Build

Use a Linux x86-64 host with GNU Make, a C11 compiler, Python 3, glslangValidator with SPIR-V validation, zip, JDK 17 or newer, Android platform 36, build tools 36.0.0 and the Android NDK. The build uses local toolchains and writes all generated code and binaries to the output directory.

```sh
make -C android -j2 OUT="$HOME/.cache/ushpar/android"
```

The signed file is `ushpar-demo.apk` in the output directory. The package is `org.ushpar.demo`, the launcher is `.PlayerActivity` and the minimum Android API level is 30. Both arm64-v8a and x86_64 libraries are included. The build creates a local test signing key in the output directory. Keep that key for compatible demo updates. Use a separate signing process for distribution.

Set `SDK`, `NDK` and `BUILD_TOOLS` to override toolchain discovery. The default SDK comes from `ANDROID_HOME`, `ANDROID_SDK_ROOT` or `$HOME/Android/Sdk`. The build compiles the design sources to C on the host. Only the compiled tables, runtime and player rendering modules are linked into the Android libraries.

## Controls

- Tap the design name to choose Glasswave, Sleeve, Groove or Aurora. The keyboard shortcuts are V and 1 through 4.
- Tap the center control or press Space to pause or play. P and N move between tracks. The heart remembers a separate preference for each track.
- Drag the timeline or volume level to preview a value and release to apply it. On a focused slider, Left and Right adjust the value. Both sliders expose Android range and progress actions.
- In Groove, tap the record to pause or play. Turn it to preview a seek. The default gearing is five seconds per revolution. A flick coasts before committing. Reduced motion commits immediately on release. With the record focused, Left and Right adjust the position by one second.
- In Groove, drag the Studio light wheel at the lower left of the deck. Drag right or up to increase the angle, left or down to decrease it. With the wheel focused, Left and Right change the setting by five percentage points. Hold Shift for half-point steps. Home and End select the limits. Android exposes the wheel as a 0–100 range with scroll and set-progress actions.
- Tap a cover to play it. Drag one cover onto another to reorder the visible queue. Focus a card and use Shift with Left or Right, or use the accessibility actions to move it. Q opens all five upcoming tracks.
- The wave button or M toggles reduced motion. Android's disabled animator setting takes precedence. The close button exits the demo.

## Rendering

The Android UI thread owns input and the simulated player. It submits one independent snapshot at a time to a worker. The worker caches a six-cover atlas, derives the light palette from the current cover and evaluates the shared player program.

The demo binds one authored knob, Groove’s `studio_light`. The viewer saves the angle separately from the transport and resolves the site by name on each layout. The document maps the setting to lighting direction. A turn applies immediately and keeps its last applied value on interruption. The optical wheel and its touch target share the cover placement. Android expands the touch target where needed and reserves that area from record gestures.

GPU launches start with a CPU preview, including when bitmap output is forced. By default the worker selects direct Vulkan on a hardware adapter or the portable renderer on a CPU adapter. Direct Vulkan draws into the texture's swapchain. Each acquired image serves as a color attachment. Only the worker waits on the draw fence. It checks cancellation before queuing presentation and can reuse an unpublished image on the next draw. The direct path allocates no frame readback buffer. Android composites the scaled texture beneath the native-resolution prints, labels and controls.

Use these boolean activity launch extras with a fresh instance of `org.ushpar.demo/.PlayerActivity`.

| Extras | Preferred renderer | Footer |
| --- | --- | --- |
| Defaults | Hardware Vulkan swapchain or portable renderer | Demo · Vulkan direct or Demo · CPU |
| `--ez direct true` | Vulkan swapchain, including software Vulkan adapters | Demo · Vulkan direct |
| `--ez direct false` | Vulkan offscreen image with bitmap readback | Demo · Vulkan bitmap |
| `--ez software true` | Portable software renderer, takes precedence | Demo · CPU |

A missing texture or failed presentation switches to the bitmap path. A replacement surface or changed texture size allows another direct attempt. A failure of offscreen Vulkan selects the CPU renderer. The footer identifies the renderer used. Android log tag `Ushpar` reports failures, the renderer and the optical extent. It separates initial and target-change frames from the mean worker duration for subsequent frames. The mean appears after one frame and every 30 frames thereafter. The duration measures elapsed worker time through drawing, fence completion, presentation or readback, and changed atlas preparation. It excludes UI composition and display latency. Initial samples can include pipeline creation.

The quality controller uses total worker draw time, battery saver and thermal status. A tier change waits for the active pointer to lift. The optical scene has a 1.28 megapixel ceiling. Text and control glyphs use the view's native resolution. Android samples the original print interiors from the atlas independently of optical resolution. During a card drag the renderer owns composition of the moving print and drop indicator.

The activity suspends frame submission on pause or loss of window focus. Texture destruction invalidates pending work. The worker retires the native target and releases its producer reference after the last outstanding draw. A size change replaces the swapchain while preserving the device, shader pipeline and atlas. It cancels held gestures on interruption and size changes. Rotation and saved-state restoration retain the queue, design, simulated position, user motion preference and playback controls. A restored clock starts from the saved position.

## Host checks

The native checks also need Vulkan headers and loader. The Vulkan checks require a working graphics implementation. The JNI checks build a headless receiver using the same native method declarations as the app.

```sh
make -C android -j2 check check-jni
make -C android check-vulkan check-jni-vulkan
```

The checks exercise control bounds, held input, drag destinations, simulation, saved state, Studio light ownership and illumination outside the wheel, atlas revisions, the JNI boundary, software fallback and offscreen rendering. For a Vulkan driver supporting `VK_EXT_headless_surface`, run the swapchain checks too.

```sh
make -C android check-present check-jni-present
```

The headless checks cover direct draws, cancelled presentation, resize, detach, reattachment and transitions between swapchain and offscreen rendering. Android-specific verification also requires a running app. Confirm the footer and log for each launch mode. Inspect the accessibility tree and the rendered images in both orientations. Exercise each design, slider previews, a held card drag, motion changes, background and foreground transitions, and relaunch after background process reclamation.
