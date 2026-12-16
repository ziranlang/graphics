addToLibrary({
  zx_graphics_adapter_decode__deps: ["$UTF8ToString"],
  zx_graphics_adapter_decode(id, mime, bytes, length) {
    void (async () => {
      let bitmap;
      try {
        // Blob owns a copy before the C service clears the source buffer.
        const type = UTF8ToString(mime);
        const blob = new Blob([HEAPU8.subarray(bytes, bytes + length)], { type });
        if (type === "image/svg+xml") {
          // SVG uses the browser's image decoder before bitmap creation.
          // Chromium does not decode SVG Blob inputs to createImageBitmap.
          const url = URL.createObjectURL(blob);
          try {
            const image = new Image();
            image.src = url;
            await image.decode();
            if (
              _zx_graphics_web_dimensions(id, image.naturalWidth, image.naturalHeight) <
              0
            ) {
              return;
            }
            bitmap = await createImageBitmap(image);
          } finally {
            URL.revokeObjectURL(url);
          }
        } else {
          bitmap = await createImageBitmap(blob);
        }
        const resize = _zx_graphics_web_dimensions(id, bitmap.width, bitmap.height);
        if (resize < 0) {
          return;
        }
        if (resize) {
          const scaled = await createImageBitmap(bitmap, {
            resizeWidth: resize >>> 16,
            resizeHeight: resize & 65535,
            resizeQuality: "high"
          });
          bitmap.close();
          bitmap = scaled;
        }
        if (_zx_graphics_web_ready(id, 1)) {
          Module.zxSetGraphicsImage(id, bitmap);
          bitmap = undefined;
        }
      } catch {
        _zx_graphics_web_ready(id, 0);
      } finally {
        bitmap?.close();
      }
    })();
  },
  zx_graphics_adapter_drop(id) {
    Module.zxSetGraphicsImage(id);
  }
});
