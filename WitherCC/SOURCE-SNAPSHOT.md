# Wither C++ 0.40.3 coherent release candidate source

The common base is public WitherOffic/Wither 0769a15f47f06ba2dcf33ac3ae310a22ae4b1967. Windows uses the official GitHub full installer only from a registered installation, Linux uses its exact GitHub portable updater ZIP, and macOS opens the official release page instead of self-replacing. The manual Windows portable and ZIP are not auto-updaters.

This description supersedes the previous 0.40.1 note below, not the provenance of previously shipped binaries. Platform packages must be checked against the eventual common commit. Existing WPF and repository-level publishing metadata are preserved.


# Wither C++ 0.40.1 source snapshot

This is the reviewed public C++ source subset corresponding to the Wither 0.40.1 R10 builds. Existing WPF source remains in the repository.

Frozen R10 source archive (normalized manifest) SHA-256: A4668D694706E0B6DECD44A36406A398BCB80A73AFD91125E3EDCA452E6E31F6.

The default launcher build source matches the R10 manifest except for a CMake-only presence guard around the optional Windows production QA target. Three operations-only files are excluded: tests/witherproductioncheck.cpp, tests/witherproductionread.h, and tests/witherproductiongame.h. That target is not part of the installed launcher or default build. The generated snapshot manifest, compiled runtime, local profiles, and signing material are not included. This public tree is not a byte-identical copy of the complete R10 archive. Bundled components retain their own attribution and license notices.

The Windows offline Java 8 nickname bridge is published as the original Java source (`src/WitherOfflineNameBridge.java`) and a generated C++ header containing the validated class bytes (`src/offlineplayerbridgebytes.h`). These bytes reproduce from the included source in namespace `dev.wither.offline` using Temurin javac 1.8.0_512 with `-g:none -encoding UTF-8`; reconstructed class SHA-256 is `f4632ffe431380c30924e70e3cf272ada0823a51ad9c20993893a36373680e93`. No standalone JAR, Java class or executable asset is shipped in this source snapshot. It carries a locally approved offline nickname to the existing game entry point; no online credential or service is involved.
