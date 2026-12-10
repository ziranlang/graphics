# Graphics source security review

This internal, Codex-assisted review covers the temporary private image service,
its request and ownership boundaries, format recognition, and the module's
existing Cairo SVG provider. The accompanying `report.json` identifies the Git
baseline and the SHA-256 of each reviewed source file. The image review traces
inputs from the ZX guest through native OpenSSL or browser Noble, and follows
successful buffers to the platform decoder. Decoder internals, account key
issuance and decrypted record persistence are outside the module's source scope.

## Findings

- GFX-1 is fixed. Both providers reserve at most 64 MiB per image and 96 MiB across
  one original and six thumbnails. Each request is scoped to its own handle.
  The append protocol accepts up to 32 KiB at a time. The
  sealed path checks the SHA-256 ciphertext address, tag, exact plaintext size
  and final SHA-256. The record path accepts only bounded bytes from its caller
  and checks the exact size and final SHA-256. The default encoding expects
  sealed chunks. The paths cannot be mixed for one image handle.
- GFX-2 is fixed. The providers identify an authenticated stream's image
  format before decoding. A historical unspecified type is replaced by the
  recognized type, and a declared type must agree. PNG, JPEG, GIF, WebP and
  AVIF signatures are recognized. The library or platform decoder validates
  the full file.
- GFX-3 remains open. The encoded-size and pixel ceilings bound some
  allocations. The browser checks the pixel ceiling after `createImageBitmap`
  returns, and canvas, XRender and codec allocations vary by format and
  platform. Thumbnails are retained at a maximum requested edge of 512 pixels.
  Several thumbnails can be decoding at once, and transient decoder allocations
  can precede scaling. Animated input can incur additional work inside decoders. There is
  no measured common upper bound on peak memory or decode time.
- GFX-4 is accepted for the released format. Its zero nonce is interoperable
  only with a unique key per sealed chunk. The graphics provider receives
  expected digests and keys from its caller, which owns key derivation and
  account selection. Native managed key and payload buffers are
  cleansed. Browser service-owned typed arrays are overwritten, and Java drops
  the temporary encoded array after decoding. The browser's Blob, JS strings,
  OS graphics storage, and allocator copies carry no secure erasure guarantee.
- GFX-5 is accepted. Cancel, dispose and invalid content remove the live image
  handle. A browser bitmap completed after dismissal is closed and remains
  unpublished. The native renderers evict decoded images on the next paint.
  The implementation uses process-local handles and regular compositor memory.

## Evidence

- `002c7175a9ab0051af3aba7fdb9bc2292dc1` compared C and TypeScript format
  recognition on 145 boundary cases and 2,000 mutations. The C fixture ran
  with address and undefined behavior sanitizers.
- `5a9ffe69e0ee3e5938200232c40c86b6e40f` tested rejection of an incorrect key and
  successful native decode of an independently sealed two-chunk PNG. The
  Chromium fixture verified the expected pixels and removal on dismissal.
- `a80a3b3139d382d17075dda677696b15a47e` tested the Diary dialog against a
  loopback binary server. Chromium verified the required bearer header,
  original sealed download, local replica decode with no request, rejection
  of an incorrect digest, removal after scope revocation, and text save.
- `fb7a2d527151aa20a62c806fbdddc31b5eb5` installed a separate ZX fixture on a
  Moto e6 play. The dialog's accessibility tree confirmed successful Android
  decode for the bearer-authorized upload and offline replica. It also
  confirmed rejection of an incorrect digest and dismissal of the dialog.
- `21dde5418ba8a49c5b336c7ee1caa8c70c70` verified that Chromium displays
  separate authenticated handles for a Gallery thumbnail and its full image.
- `cbb6fa09eeb4ed5e6e58280af23a08bd0c57` ran the same two-handle scenario on
  private Xvfb and verified that native rendering removed both on dismissal.

The native provider now registers a runtime-owned handle range. The runtime
uses the range to select the image callbacks. The Graphics service still
resolves request IDs against its own pool, checks bounded data, and clears
its registrations during disposal. The previous multi-image fixtures used
one provider. Runtime routing was inspected separately for this follow-up.

The Android host dependency follow-up reviewed `9854e8c`.
The shared host resolves app Java classes through the application class
loader on native-created threads. The provider source files matched
their review hashes and the manifest pins match the current cohort.

The SDK follow-up reviewed `d324637`. The package manifest pins match the
SDK cohort. The existing provider source hashes match the preceding review.

The declaration refresh advances the peer manifest pins for
ziran/host@3e9b517b8be8.

Source follow-up at `192e290`. Compared image.ts with its prior reviewed
fingerprint. The only source change is the import of fixed host or UI
bindings from the canonical core. The called binding, arguments, and
provider implementations are identical.

## C client and common photo parser

Source baseline `f5f0dfc`. Reviewed the typed C client, the checked image handle and reply shapes, and the shared photo parser. The client uses the caller’s existing provider authority. Both providers still verify digests before classification and decoding. The browser classifier takes byte ranges of at most 4 KiB within the declared content size. Temporary bridge copies remain subject to the existing allocator and VM erasure limits.

Local tests matched seven public declarations, record and sealed PNG replies on Linux, Chromium output pixels and 3,699 header cases. A raw browser service request exercised the C classifier with no typed Graphics call in the app. An Android fixture linked the real provider and C client for both ARM ABIs.

The manifest follow-up at `3ecfbedcddc8` verified the description edit.
All other manifest fields and reviewed source fingerprints matched.
