# Release checklist

1. Confirm `VERSION`, `CHANGELOG.md`, launcher version and intended `v` tag agree. `cmake/bozo_engine.json` pins a published BozoEngine release (version and SHA-256).
2. Run native regression suites and `python -I tests/test_release_tools.py`. Keep logs outside tracked source.
3. Build through the shared bench lock. Run `tools/make_release.py --version VERSION --kit KIT --out OUT --with-sources`.
   This exports committed source and builds the static launcher with the pinned offline kit.
4. Verify the player ZIP with `--verify-zip`, verify both SHA-256 files, and inspect licences and corresponding sources.
   No executable from the game, overlay, sound module, disc archive, save or generated game source may be shipped.
5. Extract to a separate writable player installation. Run the bundled compiler check and launcher `--self-check`
   with an invalid disc. Check English/French screens and error handling. Exercise cancel/resume with the owner's disc.
6. Prepare from an unmodified SLUS-20018 disc with the bundled tools. Test Play, copied saves, gameplay,
   movies and their captions, sound, the room backgrounds, settings (Video and Game tabs, widescreen) and in-game Quit. Move the installation and recheck Play and preparation.
   Preserve the original saves and checkpoint; use isolated copies for automated runs.
7. Push the scoped branch, open a PR, wait for all checks, review and merge. Tag the merged version on main.
8. Wait for the version-tag release workflow; check the draft's player ZIP, checksum and toolchain source ZIP/checksum,
   and the Linux archive (`-linux.tar.gz`, made by the workflow's linux job with `make_release.py --linux`) with
   `--verify-zip` and `sha256sum -c`. On Linux (Docker is enough), extract it, prepare from the disc through
   `onimusha-launcher --selftest` or `python3 source/tools/oni_build.py`, and play.
   The AppImage (`-x86_64.AppImage`, made of that archive by the same job) needs its sources beside it
   (`-x86_64.AppImage-sources.tar`: its GCC, binutils and others are GPL or LGPL). On a system without a compiler
   (an Arch container without headers or Python, `/dev/fuse` passed in): it unpacks, `--selftest` prepares and plays, `--play`
   starts the game, a newer AppImage updates the folder and `--play` then opens the launcher. A real Steam Deck, in Desktop
   and Gaming Mode, when someone has one. RecompLauncher unpacks the AppImage without running it
   (`tools/check_recomplauncher.py`): once the first release with one is out, its store's Linux file pattern for this port
   must change from `Onimusha_Recomp-*-linux.tar.gz` to `Onimusha_Recomp-*-x86_64.AppImage` (the owner does it on the site).
   Publish after the player checks pass. Download the published artifacts, verify hashes and install outside the checkout.
9. Confirm installed launcher `--version`, `source/release.ini`, game `built_from.ini` and release version agree.
   Record checked routes and remaining acceptance limits; do not claim a full story playthrough from smoke tests.
