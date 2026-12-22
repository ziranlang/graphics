addToLibrary({
  // Reports whether the browser can open the picture. The view decodes it again
  // from the bytes in C when it is shown.
  zx_graphics_adapter_decode__deps: ["$UTF8ToString"],
  zx_graphics_adapter_decode(id, mime, bytes, length) {
    void (async () => {
      let url;
      try {
        const blob = new Blob([HEAPU8.slice(bytes, bytes + length)], {
          type: UTF8ToString(mime)
        });
        url = URL.createObjectURL(blob);
        const image = new Image();
        image.src = url;
        await image.decode();
        if (blob.type !== "image/svg+xml") {
          (await createImageBitmap(blob)).close();
        }
        _zx_graphics_web_ready(id, image.naturalWidth, image.naturalHeight);
      } catch {
        _zx_graphics_web_ready(id, 0, 0);
      } finally {
        URL.revokeObjectURL(url);
      }
    })();
  }
});
