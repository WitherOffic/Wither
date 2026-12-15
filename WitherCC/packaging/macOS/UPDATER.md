# Wither 0.40.2: opt-in macOS updates

This isolated delta starts from 0.40.1 R4. Cherry-pick it onto the final 0.40.1/R5-derived 0.40.2 base; do not replace newer release fixes with the R4 branch. Implementation is on the separate updater development branch; no production feed, key, upload, app installation, or release was performed. Wither 0.40.1 and Windows/Linux are not changed by this option.

- Sparkle 2.10.1 official binary: https://github.com/sparkle-project/Sparkle/releases/download/2.10.1/Sparkle-for-Swift-Package-Manager.zip
- Exact SHA-256 from the official package manifest: 4c2e48a3e50ebcc2c88a58a4c7264a1a99c3c31857ce754357afb9cdb323022a
- Reference: https://sparkle-project.org/documentation/programmatic-setup/ and https://sparkle-project.org/documentation/publishing/

## Release setup, not performed during development

Set CMake WITHER_CC_RELEASE_VERSION=0.40.2 (or newer), CMAKE_OSX_ARCHITECTURES=arm64 or x86_64, and CMAKE_OSX_DEPLOYMENT_TARGET=13.0 (or later). Supply WITHER_SPARKLE_ARCHIVE as the downloaded official archive, WITHER_MAC_UPDATE_ED25519 as the public key only, and WITHER_MAC_UPDATE_FEED as the architecture's exact HTTPS appcast:
- https://witherlauncher.top/updates/macos/arm64/appcast.xml
- https://witherlauncher.top/updates/macos/x64/appcast.xml

With none of these three options, the updater is disabled. Partial/conflicting options or a changed framework archive are fatal at configure time. Keep EdDSA private material outside the checkout/build/CI logs. Run the existing macdeployqt and packaging steps, then sign nested Sparkle helpers/framework and final Wither.app with the established Developer ID following Sparkle's signing instructions. Verify all slices (including Sparkle helper services), bundle metadata and roles via codesign, lipo and spctl, notarize/staple, and only then create an architecture-specific ZIP of the full app. Do not mix the Sparkle appcast with the Windows update manifest.

Sign both appcast and archive with the official Sparkle tooling. Signed appcasts must contain a channel-level sparkle:bundleIdentifier exactly matching top.witherlauncher.wither. Appcasts must use the stable channel (no channel tag), no deltas, macOS 13+ minimum, a canonical three-part increasing version, identical build/display version and nonzero ZIP size. Place the ZIP at the same origin in the chosen architecture directory: Wither-macos-arm64-0.40.3.zip or Wither-macos-x64-0.40.3.zip for a subsequent 0.40.3 release. Avoid redirects and keep package names immutable. Each ZIP must contain the same bundle identifier and the exact named architecture. Check both appcast and archive signatures in CI before distribution.

The launcher probes signed metadata at startup and once a day. It does not autoinstall, and checks restart safety at the arrow click, offer verification and final install. The approved version cannot change underneath the click. Sparkle performs authenticated archive extraction, bundle replacement and relaunch only; it receives no user support directory path. A Finder or system authorization dialog may still be necessary for a protected installation location. Existing releases without a compiled updater must upgrade manually once.

## Required native acceptance before release enablement

Use separate ephemeral profile/support directories and app copies (not the user's installed app), on ARM64 and Intel. Test no-feed builds first. Then test a signed staging feed and two builds, wrong or absent appcast signature, valid feed with a tampered/unsigned archive, wrong bundle architecture, same/downgrade version, changed offer after click, and restart blocked before click and while preparing by game/server/transfer/settings/chat. Confirm bundle replacement plus relaunch with no data loss, and no install when processing is denied. Unsigned/invalid feed tests must see no green arrow, not merely an install-time error. Do not release until these run through the actual native entry point.

## Loopback bridge regression

Run tests/Test-MacSparkleLoopback.sh with the verified Sparkle ZIP and Qt SDK. It constructs disposable apps for only the requested architecture and a random test-only bundle identifier. It runs the existing native bridge through the same revision-bound call as the green arrow, with a localhost-only fixture allowlist and ephemeral file-only signing keys. No production trust or system settings are modified. Supported modes: positive, unsigned, tampered. It does not replace the real launcher or verify production HTTPS/Developer ID/notarization. The packaged launcher mock green-arrow test is independent: --launcher-update-arrow-test through its deployed Cocoa platform.