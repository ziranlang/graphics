// Keep the signature and container bounds in sync with signature.h.
function matches(bytes: Uint8Array, offset: number, signature: string): boolean {
  for (let i = 0; i < signature.length; i++) {
    if (bytes[offset + i] !== signature.charCodeAt(i)) {
      return false;
    }
  }
  return true;
}

function uint32BE(bytes: Uint8Array, offset: number): number {
  return (
    bytes[offset] * 0x1000000 +
    bytes[offset + 1] * 0x10000 +
    bytes[offset + 2] * 0x100 +
    bytes[offset + 3]
  );
}

function uint32LE(bytes: Uint8Array, offset: number): number {
  return (
    bytes[offset + 3] * 0x1000000 +
    bytes[offset + 2] * 0x10000 +
    bytes[offset + 1] * 0x100 +
    bytes[offset]
  );
}

function avifBrand(bytes: Uint8Array, offset: number): boolean {
  return matches(bytes, offset, "avif") || matches(bytes, offset, "avis");
}

function isAvif(bytes: Uint8Array): boolean {
  if (bytes.length < 16 || !matches(bytes, 4, "ftyp")) {
    return false;
  }
  let boxSize = uint32BE(bytes, 0);
  let brandStart = 8;
  if (boxSize === 1) {
    boxSize = uint32BE(bytes, 8) * 0x100000000 + uint32BE(bytes, 12);
    brandStart = 16;
  }
  const compatibleStart = brandStart + 8;
  if (
    !Number.isSafeInteger(boxSize) ||
    boxSize < compatibleStart ||
    boxSize > bytes.length ||
    (boxSize - compatibleStart) % 4 !== 0
  ) {
    return false;
  }
  if (avifBrand(bytes, brandStart)) {
    return true;
  }
  for (let offset = compatibleStart; offset < boxSize; offset += 4) {
    if (avifBrand(bytes, offset)) {
      return true;
    }
  }
  return false;
}

function isWebp(bytes: Uint8Array): boolean {
  if (bytes.length < 20 || !matches(bytes, 0, "RIFF") || !matches(bytes, 8, "WEBP")) {
    return false;
  }
  const riffSize = uint32LE(bytes, 4);
  if (riffSize < 12 || riffSize % 2 !== 0 || riffSize > bytes.length - 8) {
    return false;
  }
  const end = 8 + riffSize;
  for (let offset = 12; end - offset >= 8;) {
    const chunkSize = uint32LE(bytes, offset + 4);
    const paddedSize = chunkSize + (chunkSize % 2);
    if (paddedSize > end - offset - 8) {
      return false;
    }
    if (
      matches(bytes, offset, "VP8 ") ||
      matches(bytes, offset, "VP8L") ||
      matches(bytes, offset, "VP8X")
    ) {
      return chunkSize !== 0;
    }
    offset += 8 + paddedSize;
  }
  return false;
}

// Identify the photo header. The decoder validates the image payload.
export function photoType(bytes: Uint8Array): string | undefined {
  if (bytes.length >= 8 && matches(bytes, 0, "\x89PNG\r\n\x1a\n")) {
    return "image/png";
  }
  if (bytes.length >= 3 && matches(bytes, 0, "\xff\xd8\xff")) {
    return "image/jpeg";
  }
  if (
    bytes.length >= 6 &&
    (matches(bytes, 0, "GIF87a") || matches(bytes, 0, "GIF89a"))
  ) {
    return "image/gif";
  }
  if (isWebp(bytes)) {
    return "image/webp";
  }
  return isAvif(bytes) ? "image/avif" : undefined;
}
