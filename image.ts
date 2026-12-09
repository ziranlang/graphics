import { parseJson } from "ziran";
import type { ImageHandle } from "ziran";
import { service } from "ziran/host";
import { encodeHex } from "../bytes/hex";
import { isObject } from "../json/json";

export interface SealedChunk {
  size: number;
  address: string;
  key: string;
  aad: string;
}

export type ImageStatus = "pending" | "ready" | "failed";
const host = service("graphics");

function call(request: string): Record<string, unknown> | undefined {
  const reply = host(request);
  const result = reply === undefined ? undefined : parseJson(reply);
  if (
    result === undefined ||
    !result.ok ||
    !isObject(result.value) ||
    result.value.error !== undefined
  ) {
    return undefined;
  }
  return result.value;
}

export function beginImage(
  mime: string,
  size: number,
  hash: string,
  encoding = "sealed",
  edge = 0
): ImageHandle | undefined {
  const result = call(
    JSON.stringify({ op: "begin", mime, size, hash, encoding, edge })
  );
  if (
    result === undefined ||
    typeof result.id !== "number" ||
    result.id < 1 ||
    result.id > 2147483647 ||
    Math.floor(result.id) !== result.id
  ) {
    return undefined;
  }
  return { __ziranImage: result.id, mime };
}

export function beginChunk(image: ImageHandle, chunk: SealedChunk): boolean {
  return (
    call(
      JSON.stringify({
        op: "chunk",
        id: image.__ziranImage,
        size: chunk.size,
        address: chunk.address,
        key: chunk.key,
        aad: chunk.aad
      })
    ) !== undefined
  );
}

export function appendImage(image: ImageHandle, bytes: number[]): boolean {
  if (!bytes.length || bytes.length > 32768) {
    return false;
  }
  return (
    call(
      JSON.stringify({ op: "append", id: image.__ziranImage, bytes: encodeHex(bytes) })
    ) !== undefined
  );
}

export function appendRecordImage(image: ImageHandle, bytes: string): boolean {
  if (!bytes.length || bytes.length > 65536) {
    return false;
  }
  return (
    call(JSON.stringify({ op: "record", id: image.__ziranImage, bytes })) !== undefined
  );
}

export function finishImage(image: ImageHandle): boolean {
  return call(JSON.stringify({ op: "finish", id: image.__ziranImage })) !== undefined;
}

export function pollImage(image: ImageHandle): ImageStatus {
  const reply = call(JSON.stringify({ op: "poll", id: image.__ziranImage }));
  if (reply === undefined || typeof reply.ready !== "boolean") {
    return "failed";
  }
  return reply.ready ? "ready" : "pending";
}

export function cancelImage(image: ImageHandle): void {
  call(JSON.stringify({ op: "cancel", id: image.__ziranImage }));
}
