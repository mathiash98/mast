<sub>[Mast](../README.md) / [Docs](../README.md#docs) / Mast on iPhone and iPad</sub>

# Mast on iPhone and iPad

**An app for whoever works on it, built by yourself, signed by yourself, and with a debugger's help to be fast.** It lists the Windows
programs that you put into its folder, runs them, and shows their windows on one screen. It is made on Linux or on a Mac, with no Xcode
and no SDK of Apple's. There is no finished app to download.

| At a glance | |
| --- | --- |
| Needs | iOS or iPadOS 17.4 or later, and a processor from the A13 or M1 on for translated code |
| Runs | 64-bit Windows programs: console programs, windows, sound, controllers, the internet, videos, Direct3D by Mullion |
| Speed | Translated only with a [debugger](#translated-code), else interpreted, which is far slower |
| Not there | [What is missing](#what-is-missing) |

**On this page:** [Building it](#building-it) · [Installing it](#installing-it) · [Using it](#using-it) · [Translated code](#translated-code) · [What is missing](#what-is-missing)

## Building it

`ios/build.sh` takes what `build.sh` makes of the tables, `cpu/` and `runtime/`, so [that](technical.md#building-and-testing) comes first. It wants these:

| Variable | What it names |
| --- | --- |
| `LLVM` | The folder with clang, lld and LLVM's tools, 18 or newer |
| `DARWIN` | A folder with Apple's open headers, `any-darwin-any`, and `libSystem.tbd`. [Zig](https://ziglang.org) 0.16 has them in `lib/libc/include` and `lib/libc/darwin` |
| `LIBCXX` | Zig's `lib`, which has the sources of the C++ library |
| `METAL_CPP` | Apple's [metal-cpp](https://developer.apple.com/metal/cpp/) |
| `LLVM_SOURCE` | [llvm-project](https://github.com/llvm/llvm-project) 23, for Mullion's shaders |
| `LLVM_BUILT` | Where `ios/mullion/llvm.sh` puts its libraries for iOS |
| `FFMPEG_BUILT` | Where `ios/media/ffmpeg.sh` puts FFmpeg and dav1d for iOS |

```sh
ios/build.sh core readers host resources copies   # Mast itself: seconds
ios/build.sh test                                 # on Linux: programs in the app's process, interpreted and translated

tools/engines.sh fetch mullion
export SYSROOT=$PWD/build/ios/sdk
ios/mullion/llvm.sh "$LLVM_SOURCE" "$LLVM_BUILT"  # once, and long
ios/build.sh mullion                              # Direct3D

ios/media/ffmpeg.sh DAV1D FFMPEG "$FFMPEG_BUILT"  # once, from the sources that third_party/sources.txt names
ios/build.sh input audio net media                # controllers, sound, the internet, videos

ios/build.sh app                                  # build/ios/Mast.ipa
```

The app has what was built before it: without `mullion` there is no Direct3D, and without `media` no videos. `input`, `audio`, `net`
and `media` need the C++ library that `mullion` makes. `ENGINES` says how many programs can use a bridge at a time.

## Installing it

The app isn't signed. What signs and installs an app with your own Apple account does it: the
libraries in `Frameworks` have to be signed too, which such tools do. The signature has to allow debugging (`get-task-allow`), as one for development does.

## Using it

1. Put each program's folder into **On My iPad › Mast › Programs** with the Files app, or from a computer. All programs in there up to four folders deep are in the menu.
2. Choose in the menu's first line how programs run: translated by StikDebug, translated by a computer's debugger, or interpreted.
3. Touch a program. When it has a window, its screen replaces the menu, and the menu is back when it has ended.

- **Touch** is the mouse: one finger is its left button, two fingers are its right one.
- **A mouse, a trackpad or a keyboard** that is attached works as on a PC. The button **Keyboard** shows the one on the screen.
- **Controllers** work as in [Sound, video and controllers](sound-and-controllers.md). The menu has one for the screen, too.
- **What a program prints** is on the screen under its windows and in `mast.txt` in the app's folder, with what Mast says about it.
- **Drive C:** is the app's folder `Windows`.
- iOS lets no app draw in the background, so a program waits there with its next picture.

## Translated code

iOS runs only code that was signed, and Mast makes arm64 code out of x86 code as a program runs. Memory for that is there only when it is switched on from outside of the app,
by a debugger. The app can't do that by itself, and Mast has no way around it. **Without a debugger every program is interpreted.**

The debugger attaches to the running app, and answers the breakpoint `brk #0xf00d`, at which register `x16` says what is wanted:

| `x16` | What the debugger does |
| --- | --- |
| 1 | Allocates `x1` bytes that can be read and run, in the app, writes to each of their pages once, and puts the address into `x0` |
| 0 | Detaches. The app goes on without it |

After either it sets the program counter 4 further. Every other signal is the app's own and is passed on to it. [`ios/app/debugger.js`](../ios/app/debugger.js) is
that as a script.

- **StikDebug**, a debugger as an app on the same device, gets that script from Mast when a program starts. StikDebug itself has to be set up once with a pairing file, which a computer makes.
- **A computer's debugger** attaches while the app waits for it, two minutes at most, and does the same. The app tells its process's number.

It is asked for once each time the app is opened, before the first program that is to be translated. All programs together have 128 MB for translated code: see `ios/jit.c`.

## What is missing

- **32-bit programs.** The menu leaves them out.
- **OpenGL, Vulkan, .NET, printing, web views, GDI+ and Direct2D.** Their bridges aren't built for iOS yet.
- **Windows' own TLS** (Schannel), **keys that are kept by a name**, the lists of sockets and of the network's settings, and being told of changes in a folder.
- **A microphone, MIDI music without an instrument attached, writing films, and videos decoded by the graphics chip.**
- **More than eight programs at a time**: the first and seven that it starts.

---

← [The build for Rosetta 2](rosetta.md) · [Docs](../README.md#docs) · Next: [Making a release](releasing.md) →
