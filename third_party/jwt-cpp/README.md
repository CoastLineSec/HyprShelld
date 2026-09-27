# jwt-cpp

Unmodified headers from [jwt-cpp v0.7.2](https://github.com/Thalhammer/jwt-cpp/releases/tag/v0.7.2),
limited to the core and its bundled picojson adapter. The release archive
`https://github.com/Thalhammer/jwt-cpp/archive/refs/tags/v0.7.2.tar.gz` has SHA-256
`6e815d86c168eb521a27937d603747dec0ca3c39ffc12d6fa72e2cf78a5b02d2`.

jwt-cpp is MIT licensed; see [LICENSE](LICENSE). The bundled picojson header
contains its BSD-2-Clause copyright and license notice; see
[LICENSE.picojson](LICENSE.picojson). Both notices accompany binary packages.

HyprShelld supplies the small build-only CMake target and links the system
OpenSSL 3 crypto library. Upstream headers are not modified or installed as
public development headers. Dependency updates must preserve explicit ID-token
claim, key-selection, strict JSON and DPoP verification coverage.
