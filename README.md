# Vector rendering

`cairo_x11.c` paints the UI host's SVG geometry on an X11 window.
It registers through the host's drawing interface and owns no application state.
The checked native compiler includes it and `cairo-xlib` only when the compiled
program constructs an SVG element. Core execution and native apps without SVG
do not link Cairo. The full desktop UI runner includes the painter.

Android uses `SvgRenderer.java` and the small JNI adapter in
`src/platform/android/svg.c`. Browsers use SVG DOM elements. Geometry parsing,
clipping, ownership and native hit bounds belong to `src/ui/svg.c`; path parsing
and elliptical arc flattening live in `src/ui/svg_path.c`. Chart
calculations and series batching belong to `modules/charts/`. Separate
`M`/`L` contours share a drawing path without connecting different series.

The supported SVG subset is documented in `docs/typescript.md`. This module
does not claim a complete SVG implementation.

## Private image sources

`image.ts` supplies a temporary `ImageHandle` for an `<img>` element. Its C99
client compiles to portable ZX and uses the `graphics` host service for image
storage, authentication and platform decoding. The browser service uses WebAssembly
for OpenSSL and `createImageBitmap` for decoding.
Start with an expected byte length, SHA-256 digest and media type. Use
`application/octet-stream` for a historical record without a declared type.
The default `sealed` encoding takes ChaCha20-Poly1305 chunks with their
ciphertext addresses, keys and associated data. Each chunk uses the zero nonce
defined by the stored format and needs a key unique to that chunk. The
`record` encoding takes hex from previously authenticated account records.
`appendImageFile(image, path)` reads a whole picture from the app's own files
instead; it has to be exactly as long as announced.

Both encodings verify the entire image digest and its format signature before
providing bytes to the platform decoder. PNG, JPEG, WebP, GIF, AVIF and SVG are
recognized. Actual decoding depends on the operating system's image codecs.
Use `pollImage` to observe `pending`, `ready` or `failed`. A native decoder
reports its result after the handle is passed to a visible `<img>`. Call
`cancelImage` when the view closes or its account changes.

An optional `edge` in `beginImage` requests a thumbnail with that maximum
dimension in pixels. The pool has seven general handles per runtime and 128 additional slots for
thumbnails requesting at most 128 pixels and containing at most 128 KiB of
encoded data each. Small images use those additional slots first. Encoded
reservations are bounded to 96 MiB across the pool and
64 MiB per handle. Thumbnails retain aspect ratio and use the same integrity
checks as originals.
