# Wither 0.40.4 development integration intake

This local branch starts at exact public 0.40.3 source cb502414. Not a release or publish command.

- Integrated: verified selected Modrinth/Fabric updates with local and declared nested dependency checks (source commits bfbc068 and b2198a38).
- Integrated: local NTFS client pack backup speed and safety (source commit 8b383f18). Native UI smoke belongs to the originating QA run; do not infer cross-platform testing.
- Integrated pending strict native Windows smoke: Microsoft-only avatar behavior (source commit 226471a9). Do not advertise as release-certified until native check resolves.
- Pending intake: tray changes after native acceptance; compact Settings + gear/progress/full redesign remains isolated and intentionally not merged.
- Pending review: reconcile the separate Java/import/launch QA worktrees against cb502414 before cherry-picking any additional delta. Do not equate synthetic tests or launch initialization with real pack main-menu verification.
- Pending release validation: Windows x64, Linux x64 and macOS Intel/Apple Silicon binaries and platform-native smoke; no package is approved for release.

CMake PROJECT_VERSION sets development runtime version 0.40.4. Packagers which explicitly configure the release number must still pass WITHER_CC_RELEASE_VERSION=0.40.4. Feed/ownership safety checks still require an explicit release setting; historical version fixtures are unchanged.
