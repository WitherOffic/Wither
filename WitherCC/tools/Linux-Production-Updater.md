# Linux x64 GitHub updates

Build from coherent frozen source with an explicit release version, native x86_64, WITHER_LINUX_GITHUB_UPDATER=ON, and no legacy feed or public-key flags. Discover official stable Latest for WitherOffic/Wither; require exact Wither-linux-x64-update.zip and its GitHub SHA-256 and size. The manual Wither-linux-x64.tar.gz is made from the same dependency-complete portable root. External signatures are not required in GitHub mode.

Run Package-Linux-PortableUpdate.py with the release version, prepared Qt runtime and a new output folder. It verifies the executable version, renders the marker and README in one temporary copy, and packages both artifacts from that copy. Never overwrite an existing package. Extract the manual tar to an owned writable home directory, keep player data outside it, and never use sudo. Keep GitHub test transports and QA switches out of release packages.
