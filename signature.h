#ifndef ZIRAN_GRAPHICS_SIGNATURE_H
#define ZIRAN_GRAPHICS_SIGNATURE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef const unsigned char *(*ZxPhotoRead)(void *context, size_t offset,
                                            size_t length);

typedef struct {
  size_t size;
  const unsigned char *bytes;
  ZxPhotoRead read;
  void *context;
} ZxPhotoInput;

static const unsigned char *zx_photo_at(const ZxPhotoInput *input, size_t offset,
                                        size_t length) {
  if (offset > input->size || length > input->size - offset) {
    return NULL;
  }
  return input->bytes ? input->bytes + offset
                      : input->read(input->context, offset, length);
}

static uint32_t zx_photo_u32_be(const unsigned char *bytes) {
  return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
         ((uint32_t)bytes[2] << 8) | bytes[3];
}

static uint32_t zx_photo_u32_le(const unsigned char *bytes) {
  return ((uint32_t)bytes[3] << 24) | ((uint32_t)bytes[2] << 16) |
         ((uint32_t)bytes[1] << 8) | bytes[0];
}

static int zx_photo_matches(const unsigned char *bytes, const char *signature,
                            size_t length) {
  for (size_t i = 0; i < length; i++) {
    if (bytes[i] != (unsigned char)signature[i]) {
      return 0;
    }
  }
  return 1;
}

static int zx_photo_avif_brand(const unsigned char *bytes) {
  return zx_photo_matches(bytes, "avif", 4) || zx_photo_matches(bytes, "avis", 4);
}

static int zx_photo_is_avif(const ZxPhotoInput *input, const unsigned char *header) {
  if (input->size < 16 || !zx_photo_matches(header + 4, "ftyp", 4)) {
    return 0;
  }
  uint64_t box_size = zx_photo_u32_be(header);
  size_t brand_start = 8;
  if (box_size == 1) {
    box_size =
        ((uint64_t)zx_photo_u32_be(header + 8) << 32) | zx_photo_u32_be(header + 12);
    brand_start = 16;
  }
  // The box must contain a major brand, a minor version and whole FourCCs.
  size_t compatible_start = brand_start + 8;
  if (box_size < compatible_start || box_size > input->size ||
      (box_size - compatible_start) % 4 != 0) {
    return 0;
  }
  const unsigned char *brand = zx_photo_at(input, brand_start, 4);
  if (!brand || zx_photo_avif_brand(brand)) {
    return brand != NULL;
  }
  for (size_t at = compatible_start; at < (size_t)box_size; at += 4) {
    brand = zx_photo_at(input, at, 4);
    if (!brand || zx_photo_avif_brand(brand)) {
      return brand != NULL;
    }
  }
  return 0;
}

static int zx_photo_is_webp(const ZxPhotoInput *input, const unsigned char *header) {
  if (input->size < 20 || !zx_photo_matches(header, "RIFF", 4) ||
      !zx_photo_matches(header + 8, "WEBP", 4)) {
    return 0;
  }
  uint32_t riff_size = zx_photo_u32_le(header + 4);
  // The RIFF size excludes the eight bytes for the RIFF FourCC and size.
  if (riff_size < 12 || riff_size % 2 != 0 || riff_size > input->size - 8) {
    return 0;
  }
  size_t end = 8 + (size_t)riff_size;
  for (size_t offset = 12; end - offset >= 8;) {
    const unsigned char *chunk = zx_photo_at(input, offset, 8);
    if (!chunk) {
      return 0;
    }
    uint32_t chunk_size = zx_photo_u32_le(chunk + 4);
    uint64_t padded_size = (uint64_t)chunk_size + chunk_size % 2;
    if (padded_size > end - offset - 8) {
      return 0;
    }
    if (zx_photo_matches(chunk, "VP8 ", 4) || zx_photo_matches(chunk, "VP8L", 4) ||
        zx_photo_matches(chunk, "VP8X", 4)) {
      return chunk_size != 0;
    }
    offset += 8 + (size_t)padded_size;
  }
  return 0;
}

// Identify the photo header. The decoder validates the image payload.
static const char *zx_photo_type_from(const ZxPhotoInput *input) {
  size_t size = input->size;
  if (size < 3) {
    return NULL;
  }
  unsigned char header[16];
  size_t header_size = size < sizeof header ? size : sizeof header;
  const unsigned char *start = zx_photo_at(input, 0, header_size);
  if (!start) {
    return NULL;
  }
  memcpy(header, start, header_size);
  if (size >= 8 && zx_photo_matches(header, "\x89PNG\r\n\x1a\n", 8)) {
    return "image/png";
  }
  if (size >= 3 && zx_photo_matches(header, "\xff\xd8\xff", 3)) {
    return "image/jpeg";
  }
  if (size >= 6 && (zx_photo_matches(header, "GIF87a", 6) ||
                    zx_photo_matches(header, "GIF89a", 6))) {
    return "image/gif";
  }
  if (zx_photo_is_webp(input, header)) {
    return "image/webp";
  }
  return zx_photo_is_avif(input, header) ? "image/avif" : NULL;
}

static inline const char *zx_photo_type(const unsigned char *bytes, size_t size) {
  ZxPhotoInput input = {.size = size, .bytes = bytes};
  return bytes ? zx_photo_type_from(&input) : NULL;
}

/* SVG is an image format, but not a photo format. As with raster signatures,
 * this identifies the format; the platform decoder validates its contents. */
static inline const char *zx_image_type(const unsigned char *bytes, size_t size) {
  const char *photo = zx_photo_type(bytes, size);
  if (photo || !bytes) {
    return photo;
  }
  size_t at = size >= 3 && !memcmp(bytes, "\xef\xbb\xbf", 3) ? 3 : 0;
  for (;;) {
    while (at < size && (bytes[at] == ' ' || bytes[at] == '\t' || bytes[at] == '\r' ||
                         bytes[at] == '\n')) {
      at++;
    }
    if (size - at >= 5 && !memcmp(bytes + at, "<?xml", 5)) {
      at += 5;
      while (size - at >= 2 && memcmp(bytes + at, "?>", 2)) {
        at++;
      }
      if (size - at < 2) {
        return NULL;
      }
      at += 2;
    } else if (size - at >= 4 && !memcmp(bytes + at, "<!--", 4)) {
      at += 4;
      while (size - at >= 3 && memcmp(bytes + at, "-->", 3)) {
        at++;
      }
      if (size - at < 3) {
        return NULL;
      }
      at += 3;
    } else {
      break;
    }
  }
  if (size - at >= 5 && !memcmp(bytes + at, "<svg", 4)) {
    unsigned char next = bytes[at + 4];
    if (next == ' ' || next == '\t' || next == '\r' || next == '\n' || next == '>' ||
        next == '/') {
      return "image/svg+xml";
    }
  }
  return NULL;
}

#endif
