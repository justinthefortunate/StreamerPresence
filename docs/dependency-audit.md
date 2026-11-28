# Dependency and distribution review

## Evidence

GitHub Actions run 46108730963, attempt 2, commit 8cc6865d3be54e1a020e18413d62dc3eee63d36a: eight regression suites passed, portable and installed CPU inference smoke tests passed, and the vcpkg cache was saved. The dependency-review artifact (15254552575) contains the actual package names, status file, collected licenses and toolchain revision.

- vcpkg revision: `a954e2f0aac7d731cae54c20c8dff61f0624e054`
- Architecture: x64-windows-static; 72 target package names.
- 71 target packages had copyright files; the sole exception was boost-uninstall 1.92.0.
- The actual vcpkg port at the audited revision explicitly sets VCPKG_POLICY_EMPTY_PACKAGE and only configures a CMake wrapper. Its manifest states MIT and identifies it as an internal uninstall helper. It does not supply linked runtime code; the wrapper is not distributed in the installer.
- OpenCV NanoDet model hash independently matches the upstream published model. Its Apache 2.0 license accompanies the model.
- The collected wxWidgets notice includes its binary distribution exception; the application links static libraries.
- Other collected notices include Apache, BSD, MIT, Boost, ISC, zlib, PNG and other permissive terms. The XZ notice distinguishes the 0BSD library (liblzma) from GPL/LGPL command-line components. Only the application and model are installed, not the XZ command-line tools. Windows OpenGL SDK import libraries are build inputs, not separately shipped SDK components.
- The JPEG notice requires acknowledgment in binary product documentation; THIRD_PARTY_NOTICES.md includes it.
- Preserve all upstream notices, including relevant attribution and patent notices. The release build collects all available port copyright files, copies the documentation and Inno Setup license, and checks installed file hashes. Missing notices other than the verified build-only exception fail the build.

## Packaging verification

Run 46124023160 passed all eight regression suites, both CPU inference smoke tests, the dependency notice gate and the installed notice/model hash check. It restored the new dependency cache. The clean source archive was generated without Git history. The subsequent MIT-licensed installer must pass the same checks with the project license included.

## Release gates

The above is an engineering review, not a legal opinion or exhaustive dependency-code provenance audit. Check the final build and actual package contents. The source tree's initial credential/private-path scan is heuristic, not proof of absence. Retain the private development repository and do not expose its history; a Git archive of the reviewed tree contains no .git data. Import a reviewed snapshot into a new clean repository, after owner approval of source licensing and publication. Do not publish old branches, tags or build artifacts. The updater targets the public repository `justinthefortunate/StreamerPresence`; its URL and release-policy tests have been updated for this name.

The owner approved MIT licensing of the original project source on November 28, 2026. Third-party licenses are unchanged. The installer is currently unsigned, and the public update download path remains untested. Do not advertise Authenticode verification. Re-audit when the dependency revision or linked features change.
