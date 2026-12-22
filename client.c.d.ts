export function zx_graphics_begin_image(
  transport: unknown,
  mime: unknown,
  size: unknown,
  hash: unknown,
  encoding: unknown,
  edge: unknown
): unknown;

export function zx_graphics_begin_chunk(
  transport: unknown,
  image: unknown,
  chunk: unknown
): unknown;

export function zx_graphics_append_image(
  transport: unknown,
  image: unknown,
  bytes: unknown,
  encode: unknown
): unknown;

export function zx_graphics_append_record(
  transport: unknown,
  image: unknown,
  bytes: unknown
): unknown;

export function zx_graphics_append_file(
  transport: unknown,
  image: unknown,
  path: unknown
): unknown;

export function zx_graphics_finish_image(transport: unknown, image: unknown): unknown;

export function zx_graphics_poll_image(transport: unknown, image: unknown): unknown;

export function zx_graphics_cancel_image(transport: unknown, image: unknown): void;
