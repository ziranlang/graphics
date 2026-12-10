import type { ImageHandle } from "ziran";
import { native, service } from "ziran";
import { encodeHex } from "../bytes/hex";

export interface SealedChunk {
  size: number;
  address: string;
  key: string;
  aad: string;
}

export type ImageStatus = "pending" | "ready" | "failed";
const host = service("graphics");

type Transport = (request: string) => string | undefined;
const begin: (
  host: Transport,
  mime: string,
  size: number,
  hash: string,
  encoding: string,
  edge: number
) => ImageHandle | undefined = native("graphics.beginImage");
const chunkImage: (host: Transport, image: ImageHandle, chunk: SealedChunk) => boolean =
  native("graphics.beginChunk");
const append: (
  host: Transport,
  image: ImageHandle,
  bytes: number[],
  encode: (bytes: number[]) => string
) => boolean = native("graphics.appendImage");
const record: (host: Transport, image: ImageHandle, bytes: string) => boolean = native(
  "graphics.appendRecordImage"
);
const finish: (host: Transport, image: ImageHandle) => boolean =
  native("graphics.finishImage");
const poll: (host: Transport, image: ImageHandle) => ImageStatus =
  native("graphics.pollImage");
const cancel: (host: Transport, image: ImageHandle) => void =
  native("graphics.cancelImage");

export function beginImage(
  mime: string,
  size: number,
  hash: string,
  encoding = "sealed",
  edge = 0
): ImageHandle | undefined {
  return begin(host, mime, size, hash, encoding, edge);
}

export function beginChunk(image: ImageHandle, chunk: SealedChunk): boolean {
  return chunkImage(host, image, chunk);
}

export function appendImage(image: ImageHandle, bytes: number[]): boolean {
  return append(host, image, bytes, encodeHex);
}

export function appendRecordImage(image: ImageHandle, bytes: string): boolean {
  return record(host, image, bytes);
}

export function finishImage(image: ImageHandle): boolean {
  return finish(host, image);
}

export function pollImage(image: ImageHandle): ImageStatus {
  return poll(host, image);
}

export function cancelImage(image: ImageHandle): void {
  cancel(host, image);
}
