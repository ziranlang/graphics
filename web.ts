import { chacha20poly1305 } from "@noble/ciphers/chacha.js";
import { sha256 } from "@noble/hashes/sha2.js";

const tag = 16;
const maximum = 67108864;
const poolBytes = 96 * 1024 * 1024;
const thumbnailEdge = 512;
const thumbnailSlots = 6;
const part = 32768;
const genericMime = "application/octet-stream";
const mimeTypes = [
  "image/png",
  "image/jpeg",
  "image/webp",
  "image/gif",
  "image/avif",
  genericMime
];
const digestText = /^[0-9a-f]{64}$/;

function digest(value: unknown): value is string {
  return typeof value === "string" && value.length === 64 && digestText.test(value);
}

interface Chunk {
  size: number;
  address: string;
  key: Uint8Array;
  aad: string;
  received: number;
}

interface Content {
  id: number;
  bytes: Uint8Array<ArrayBuffer>;
  mime: string;
  size: number;
  edge: number;
  hash: string;
  sealed: boolean;
  written: number;
  chunk?: Chunk;
  decoding: boolean;
  bitmap?: ImageBitmap;
  failed: boolean;
}

function hexInto(text: string, output: Uint8Array) {
  for (let i = 0; i < output.length; i++) {
    output[i] = Number.parseInt(text.slice(2 * i, 2 * i + 2), 16);
  }
}

function matches(bytes: Uint8Array, hex: string): boolean {
  const expected = new Uint8Array(32);
  hexInto(hex, expected);
  return sha256(bytes).every((byte, index) => byte === expected[index]);
}

type PhotoType = (
  size: number,
  read: (offset: number, length: number) => string
) => string | undefined;

type ServiceHost = { native(name: string): (...args: unknown[]) => unknown };

export function prepare(host: ServiceHost) {
  let photoType: PhotoType | undefined;
  let next = 0;
  const images = new Map<number, Content>();
  let disposed = false;

  function clear(content: Content) {
    content.bytes.fill(0);
    content.chunk?.key.fill(0);
    content.bitmap?.close();
    images.delete(content.id);
  }

  function begin(q: any) {
    const edge = q.edge === undefined ? 0 : q.edge;
    if (
      !mimeTypes.includes(q.mime) ||
      !Number.isInteger(q.size) ||
      q.size < 1 ||
      q.size > maximum ||
      !Number.isInteger(edge) ||
      edge < 0 ||
      edge > thumbnailEdge ||
      (q.encoding !== "sealed" && q.encoding !== "record") ||
      !digest(q.hash)
    ) {
      return { error: "request" };
    }
    let reserved = 0,
      thumbnails = 0,
      originals = 0;
    for (const image of images.values()) {
      reserved += image.size;
      if (image.edge === 0) {
        originals++;
      } else {
        thumbnails++;
      }
    }
    if (
      next === 2147483647 ||
      q.size > poolBytes - reserved ||
      (edge === 0 ? originals !== 0 : thumbnails >= thumbnailSlots)
    ) {
      return { error: "busy" };
    }
    try {
      const content: Content = {
        id: ++next,
        bytes: new Uint8Array(q.size + tag),
        size: q.size,
        edge,
        mime: q.mime,
        hash: q.hash,
        sealed: q.encoding === "sealed",
        written: 0,
        decoding: false,
        failed: false
      };
      images.set(content.id, content);
      return { id: next };
    } catch {
      return { error: "memory" };
    }
  }

  function startChunk(active: Content, q: any) {
    if (
      active.chunk ||
      !Number.isInteger(q.size) ||
      q.size <= tag ||
      q.size > 16777216 + tag ||
      q.size - tag > active.size - active.written ||
      !digest(q.address) ||
      !digest(q.key) ||
      typeof q.aad !== "string" ||
      q.aad.length < 1 ||
      q.aad.length > 128 ||
      /[^ -~]/.test(q.aad)
    ) {
      return false;
    }
    const key = new Uint8Array(32);
    hexInto(q.key, key);
    active.chunk = { size: q.size, address: q.address, key, aad: q.aad, received: 0 };
    return true;
  }

  function append(active: Content, text: unknown): boolean {
    const chunk = active.chunk;
    if (
      !chunk ||
      typeof text !== "string" ||
      text.length > part * 2 ||
      text.length % 2 !== 0 ||
      text.length / 2 > chunk.size - chunk.received ||
      !text.length ||
      /[^0-9a-f]/.test(text)
    ) {
      return false;
    }
    const start = active.written + chunk.received;
    chunk.received += text.length / 2;
    hexInto(text, active.bytes.subarray(start, active.written + chunk.received));
    if (chunk.received < chunk.size) {
      return true;
    }
    const sealed = active.bytes.subarray(active.written, active.written + chunk.size);
    if (!matches(sealed, chunk.address)) {
      return false;
    }
    try {
      const cipher = chacha20poly1305(
        chunk.key,
        new Uint8Array(12),
        new TextEncoder().encode(chunk.aad)
      );
      const opened = cipher.decrypt(sealed);
      sealed.fill(0);
      active.bytes.set(opened, active.written);
      active.written += opened.length;
      opened.fill(0);
      chunk.key.fill(0);
      active.chunk = undefined;
      return true;
    } catch {
      return false;
    }
  }

  async function decode(active: Content) {
    active.decoding = true;
    let bitmap: ImageBitmap | undefined;
    try {
      const data = new Blob([active.bytes.subarray(0, active.size)], {
        type: active.mime
      });
      active.bytes.fill(0);
      active.bytes = new Uint8Array(0);
      bitmap = await createImageBitmap(data);
      if (
        images.get(active.id) !== active ||
        bitmap.width > 16384 ||
        bitmap.height > 16384 ||
        bitmap.width * bitmap.height > 16777216
      ) {
        active.failed = true;
        return;
      }
      const longest = Math.max(bitmap.width, bitmap.height);
      if (active.edge > 0 && longest > active.edge) {
        const scaled = await createImageBitmap(bitmap, {
          resizeWidth: Math.max(1, Math.round((bitmap.width * active.edge) / longest)),
          resizeHeight: Math.max(
            1,
            Math.round((bitmap.height * active.edge) / longest)
          ),
          resizeQuality: "high"
        });
        bitmap.close();
        bitmap = scaled;
      }
      if (images.get(active.id) === active) {
        active.bitmap = bitmap;
        bitmap = undefined;
      }
    } catch {
      active.failed = true;
    } finally {
      bitmap?.close();
    }
  }

  function request(q: any) {
    if (q?.op === "begin") {
      return begin(q);
    }
    const active = images.get(q?.id);
    if (!active) {
      return { error: "unknown" };
    }
    if (q.op === "cancel") {
      clear(active);
      return {};
    }
    if (q.op === "poll") {
      if (active.failed) {
        clear(active);
        return { error: "decode" };
      }
      return { ready: active.bitmap !== undefined };
    }
    if (active.decoding) {
      return { error: "request" };
    }
    if (active.sealed && q.op === "chunk" && startChunk(active, q)) {
      return {};
    }
    if (active.sealed && q.op === "append" && append(active, q.bytes)) {
      return {};
    }
    if (!active.sealed && q.op === "record") {
      const bytes = q.bytes;
      if (
        typeof bytes === "string" &&
        bytes.length > 0 &&
        bytes.length <= part * 2 &&
        bytes.length % 2 === 0 &&
        bytes.length / 2 <= active.size - active.written &&
        !/[^0-9a-f]/.test(bytes)
      ) {
        const end = active.written + bytes.length / 2;
        hexInto(bytes, active.bytes.subarray(active.written, end));
        active.written = end;
        return {};
      }
    }
    if (
      q.op === "finish" &&
      !active.chunk &&
      active.written === active.size &&
      matches(active.bytes.subarray(0, active.size), active.hash)
    ) {
      photoType ??= host.native("graphics.photoType") as PhotoType;
      const type = photoType(active.size, (offset, length) =>
        String.fromCharCode(...active.bytes.subarray(offset, offset + length))
      );
      if (type && (active.mime === genericMime || active.mime === type)) {
        active.mime = type;
        void decode(active);
        return { ready: false };
      }
    }
    clear(active);
    return { error: "content" };
  }

  return {
    call(input: string): string {
      if (disposed) {
        return '{"error":"unavailable"}';
      }
      if (input.length > part * 2 + 256) {
        return '{"error":"request"}';
      }
      try {
        return JSON.stringify(request(JSON.parse(input)));
      } catch {
        return '{"error":"request"}';
      }
    },
    image(id: number): ImageBitmap | undefined {
      return images.get(id)?.bitmap;
    },
    dispose() {
      disposed = true;
      for (const image of images.values()) {
        clear(image);
      }
    }
  };
}
