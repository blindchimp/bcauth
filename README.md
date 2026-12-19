# bcauth

A small cross-platform OTP authenticator built with Qt 6 / QML. It stores
TOTP and HOTP secrets in a password-protected local vault and shows the
current codes; tapping a code copies it to the clipboard.

Targets Linux, macOS, Android, and iOS.

## Features

- Argon2id key derivation, AES-256-GCM encrypted vault contents
- Import from Google Authenticator (QR image or live camera scan)
- Manual account entry, delete, and change-password
- TOTP/HOTP, SHA-1/SHA-256/SHA-512/MD5, 6 or 8 digits, custom period
- Clipboard cleared after 30 s, on lock, and when the app is backgrounded
- Optional 5-minute auto-lock (on by default)
- `bcauth-cli`: a Qt-free terminal reader for when the GUI is unavailable

## Build

Requires Qt 6.12, CMake 3.21+, `protoc`, and the `dwyco/bld/crypto8`
sources (expected at `~/git/dwyco/bld/crypto8`; override with
`-DBCAUTH_CRYPTO8_DIR=...`). Argon2 and zxing-cpp are vendored in
`third_party/`.

```sh
./build.sh                 # QT_PATH / QT_VERSION / BUILD_DIR / BUILD_TYPE
./build/bcauth
ctest --test-dir build     # core unit tests
```

Packaging: `build_appimage.sh` (Linux), `build_dmg.sh` (macOS), and
`build_zip.ps1` (Windows portable ZIP):

```powershell
.\build_zip.ps1            # finds Qt 6.12 MSVC kit, builds Release, creates bcauth-<version>-win64.zip
```

## Vault format

The vault is a directory (or a path prefix) rather than a single database:

```
bcauth.sqlite        SQLite meta: salt, KDF params, verifier, revision
bcauth.sqlite.accounts/<id>.enc   one encrypted file per account
bcauth.sqlite.deleted/<id>        tombstones for deleted accounts
bcauth.sqlite.writable.lock       advisory lock for the writing device
```

Every file is written to a temporary name and renamed, so per-account updates
are atomic and safe to sync with tools like Syncthing.

## Differences from APP.txt

- **Storage layout.** The spec asked for one SQLite vault with encrypted rows;
  the implementation keeps an unencrypted SQLite meta file plus one encrypted
  file per account, so concurrent syncs only ever rewrite a single account and
  deletions can be propagated with tombstones. A writable lock and revision
  counter guard against two devices editing at once.
- **QR decoding.** Google Authenticator's export is parsed with Qt Protobuf as
  specified, but QR decoding uses zxing-cpp (vendored) instead of doing it by
  hand; the camera is supported in addition to a QR image file.
- **Beyond TOTP.** HOTP, SHA-256/SHA-512/MD5, and 8-digit codes are supported
  in addition to plain 6-digit TOTP.
- **Extras not in the spec.** Vault location picker, password change,
  5-minute auto-lock, and the `bcauth-cli` fallback tool.
- **Platforms.** Desktop is primary; Android and iOS builds exist and are
  packaged, but see `TODO.txt` for remaining polish.
