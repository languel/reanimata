# Building Reanimata on Apple Silicon

## Requirements

- Apple Silicon Mac with Xcode installed
- [Homebrew](https://brew.sh/)

Install the current native dependencies:

```bash
brew install fltk cmake
```

Syphon sources are vendored directly in `third_party/Syphon-Framework`, so no
submodule setup is required in this repo.

## Configure

This repo now includes a modern CMake macOS build that generates an Xcode
project and defaults to an `arm64` build.

```bash
cmake -S . -B build-xcode -G Xcode
```

Syphon support is enabled automatically on macOS when
`third_party/Syphon-Framework` is present. You can disable it explicitly if
needed:

```bash
cmake -S . -B build-xcode -G Xcode -DANIMATA_ENABLE_SYPHON=OFF
```

## Build

```bash
cmake --build build-xcode --config Debug --parallel
```

The native app bundle is written to:

```text
build-xcode/Debug/Reanimata.app
```

You can launch it from Finder, with `open`, or by opening the generated Xcode
project at `build-xcode/Reanimata.xcodeproj`.

## Package

To create a portable app bundle with Homebrew FLTK dependencies copied inside
the bundle:

```bash
cmake --install build-xcode --config Debug --prefix build-package
```

The packaged app is written to:

```text
build-package/Reanimata.app
```

## Signed And Notarized Release

Apple's current notarization requirements for direct macOS distribution are:

- sign with a `Developer ID Application` certificate
- use hardened runtime
- include a secure timestamp
- avoid the `get-task-allow` entitlement

Reanimata includes a release automation script that handles build, packaging,
re-signing of embedded libraries, notarization submission, stapling, and final
zip creation.

### One-Time Setup

1. Install a `Developer ID Application` certificate in your login keychain.
2. Create a notarytool keychain profile.

Using Apple ID + app-specific password:

```bash
xcrun notarytool store-credentials reanimata-notary \
  --apple-id "you@example.com" \
  --team-id "TEAMID1234" \
  --password "app-specific-password"
```

Using an App Store Connect API key:

```bash
xcrun notarytool store-credentials reanimata-notary \
  --key "/path/to/AuthKey_ABC123XYZ.p8" \
  --key-id "ABC123XYZ" \
  --issuer "00000000-0000-0000-0000-000000000000"
```

### Build, Sign, Notarize

```bash
./scripts/release-macos.sh \
  --identity "Developer ID Application: Your Name (TEAMID1234)" \
  --notary-profile reanimata-notary
```

Outputs:

- staged app bundle: `release-package/Reanimata.app`
- final zip: `dist/macos/Reanimata-<gitsha>-macos-<arch>-notarized.zip`
- notary result JSON: `dist/macos/Reanimata-<gitsha>-macos-<arch>-notary-result.json`
- notary log JSON: `dist/macos/Reanimata-<gitsha>-macos-<arch>-notary-log.json`

### Signed Test Build Without Notarization

For internal testing only:

```bash
./scripts/release-macos.sh \
  --identity "Apple Development: Your Name (TEAMID1234)" \
  --skip-notarize
```

This produces a signed build, but Gatekeeper will still block it on other
machines unless the user explicitly bypasses the warning.

For a downloaded local test build, students can usually remove quarantine with:

```bash
xattr -dr com.apple.quarantine /path/to/Reanimata.app
```

## Notes

- The current macOS build links against Homebrew FLTK 1.4 dynamic libraries in
  `/opt/homebrew/opt/fltk/lib`.
- OpenGL is still used by the app, so the build suppresses macOS deprecation
  warnings but does not replace the renderer.
- Syphon output is macOS-only and currently builds from the vendored
  `third_party/Syphon-Framework` sources.
- iOS is not a drop-in target for this codebase yet. The current application
  depends on FLTK desktop widgets and legacy OpenGL APIs, which means an iOS
  build will require a real UI and rendering port rather than just a new target.
