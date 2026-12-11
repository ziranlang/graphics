import type { ImageHandle } from "ziran";
import { service } from "ziran";
import { encodeHex } from "../bytes/hex";
import {
  zx_graphics_append_image,
  zx_graphics_append_record,
  zx_graphics_begin_chunk,
  zx_graphics_begin_image,
  zx_graphics_cancel_image,
  zx_graphics_finish_image,
  zx_graphics_poll_image
} from "./client.c";

export interface SealedChunk {
  size: number;
  address: string;
  key: string;
  aad: string;
}

export type ImageStatus = "pending" | "ready" | "failed";
const host = service("graphics");

type Transport = (request: string) => string | undefined;
const begin = zx_graphics_begin_image as (
  host: Transport,
  mime: string,
  size: number,
  hash: string,
  encoding: string,
  edge: number
) => ImageHandle | undefined;
const chunkImage = zx_graphics_begin_chunk as (
  host: Transport,
  image: ImageHandle,
  chunk: SealedChunk
) => boolean;
const append = zx_graphics_append_image as (
  host: Transport,
  image: ImageHandle,
  bytes: number[],
  encode: (bytes: number[]) => string
) => boolean;
const record = zx_graphics_append_record as (
  host: Transport,
  image: ImageHandle,
  bytes: string
) => boolean;
const finish = zx_graphics_finish_image as (
  host: Transport,
  image: ImageHandle
) => boolean;
const poll = zx_graphics_poll_image as (
  host: Transport,
  image: ImageHandle
) => ImageStatus;
const cancel = zx_graphics_cancel_image as (
  host: Transport,
  image: ImageHandle
) => void;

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
