#ifndef ZIRAN_GRAPHICS_SIGNATURE_H
#define ZIRAN_GRAPHICS_SIGNATURE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint32_t zx_photo_u32_be(const unsigned char *bytes) {
  return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
         ((uint32_t)bytes[2] << 8) | bytes[3];
}

static uint32_t zx_photo_u32_le(const unsigned char *bytes) {
  return ((uint32_t)bytes[3] << 24) | ((uint32_t)bytes[2] << 16) |
         ((uint32_t)bytes[1] << 8) | bytes[0];
}

static int zx_photo_avif_brand(const unsigned char *bytes) {
  return memcmp(bytes, "avif", 4) == 0 || memcmp(bytes, "avis", 4) == 0;
}

static int zx_photo_is_avif(const unsigned char *bytes, size_t size) {
  if (size < 16 || memcmp(bytes + 4, "ftyp", 4) != 0) {
    return 0;
  }
  uint64_t box_size = zx_photo_u32_be(bytes);
  size_t brand_start = 8;
  if (box_size == 1) {
    box_size =
        ((uint64_t)zx_photo_u32_be(bytes + 8) << 32) | zx_photo_u32_be(bytes + 12);
    brand_start = 16;
  }
  // The box must contain a major brand, a minor version and whole FourCCs.
  size_t compatible_start = brand_start + 8;
  if (box_size < compatible_start || box_size > size ||
      (box_size - compatible_start) % 4 != 0) {
    return 0;
  }
  if (zx_photo_avif_brand(bytes + brand_start)) {
    return 1;
  }
  for (size_t at = compatible_start; at < (size_t)box_size; at += 4) {
    if (zx_photo_avif_brand(bytes + at)) {
      return 1;
    }
  }
  return 0;
}

static int zx_photo_is_webp(const unsigned char *bytes, size_t size) {
  if (size < 20 || memcmp(bytes, "RIFF", 4) != 0 || memcmp(bytes + 8, "WEBP", 4) != 0) {
    return 0;
  }
  uint32_t riff_size = zx_photo_u32_le(bytes + 4);
  // The RIFF size excludes the eight bytes for the RIFF FourCC and size.
  if (riff_size < 12 || riff_size % 2 != 0 || riff_size > size - 8) {
    return 0;
  }
  size_t end = 8 + (size_t)riff_size;
  for (size_t offset = 12; end - offset >= 8;) {
    const unsigned char *chunk = bytes + offset;
    uint32_t chunk_size = zx_photo_u32_le(chunk + 4);
    uint64_t padded_size = (uint64_t)chunk_size + chunk_size % 2;
    if (padded_size > end - offset - 8) {
      return 0;
    }
    if (memcmp(chunk, "VP8 ", 4) == 0 || memcmp(chunk, "VP8L", 4) == 0 ||
        memcmp(chunk, "VP8X", 4) == 0) {
      return chunk_size != 0;
    }
    offset += 8 + (size_t)padded_size;
  }
  return 0;
}

// Identify the photo header. The decoder validates the image payload.
static const char *zx_photo_type(const unsigned char *bytes, size_t size) {
  if (bytes == NULL) {
    return NULL;
  }
  if (size >= 8 && memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0) {
    return "image/png";
  }
  if (size >= 3 && memcmp(bytes, "\xff\xd8\xff", 3) == 0) {
    return "image/jpeg";
  }
  if (size >= 6 &&
      (memcmp(bytes, "GIF87a", 6) == 0 || memcmp(bytes, "GIF89a", 6) == 0)) {
    return "image/gif";
  }
  if (zx_photo_is_webp(bytes, size)) {
    return "image/webp";
  }
  return zx_photo_is_avif(bytes, size) ? "image/avif" : NULL;
}

#endif
