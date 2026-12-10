#include "signature.h"
#include "zx/json.h"
#include <math.h>

static ZxValue field(ZxRuntime *r, ZxValue value, const char *name) {
  return zx_get(r, value, zx_utf8(r, name));
}

static ZxValue call(ZxRuntime *r, ZxValue transport, const char *op,
                    const char *const *names, const ZxValue *values, size_t count) {
  ZxValue request = zx_object(r, NULL, NULL, 0);
  zx_set(r, request, zx_utf8(r, "op"), zx_utf8(r, op));
  for (size_t i = 0; i < count; i++) {
    zx_set(r, request, zx_utf8(r, names[i]), zx_lua_text(r, values[i]));
  }
  ZxValue wire = zx_json_stringify(r, request);
  ZxValue reply = zx_call(r, transport, &wire, 1);
  if (reply.type != ZX_STRING) {
    return zx_void();
  }
  ZxValue parsed = zx_json_parse(r, reply, 1);
  if (!zx_truth(field(r, parsed, "ok"))) {
    return zx_void();
  }
  ZxValue value = field(r, parsed, "value");
  return value.type == ZX_OBJECT && field(r, value, "error").type == ZX_VOID
             ? value
             : zx_void();
}

static ZxValue begin_image(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t argc) {
  (void)self;
  if (argc != 6) {
    return zx_void();
  }
  const char *names[] = {"mime", "size", "hash", "encoding", "edge"};
  ZxValue result = call(r, args[0], "begin", names, args + 1, 5);
  ZxValue id = result.type == ZX_VOID ? result : field(r, result, "id");
  if (id.type != ZX_NUMBER || !(id.number >= 1 && id.number <= INT32_MAX) ||
      floor(id.number) != id.number) {
    return zx_void();
  }
  ZxValue keys[] = {zx_utf8(r, "__ziranImage"), zx_utf8(r, "mime")};
  ZxValue values[] = {id, zx_lua_text(r, args[1])};
  return zx_object(r, keys, values, 2);
}

static ZxValue begin_chunk(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t argc) {
  (void)self;
  if (argc != 3) {
    return zx_boolean(0);
  }
  const char *names[] = {"id", "size", "address", "key", "aad"};
  ZxValue values[] = {field(r, args[1], "__ziranImage"), field(r, args[2], "size"),
                      field(r, args[2], "address"), field(r, args[2], "key"),
                      field(r, args[2], "aad")};
  return zx_boolean(call(r, args[0], "chunk", names, values, 5).type != ZX_VOID);
}

static ZxValue send_bytes(ZxRuntime *r, ZxValue transport, ZxValue image,
                          const char *op, ZxValue bytes) {
  const char *names[] = {"id", "bytes"};
  ZxValue values[] = {field(r, image, "__ziranImage"), bytes};
  return zx_boolean(call(r, transport, op, names, values, 2).type != ZX_VOID);
}

static ZxValue append_image(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t argc) {
  (void)self;
  if (argc != 4 || args[2].type != ZX_ARRAY || !args[2].heap->length ||
      args[2].heap->length > 32768) {
    return zx_boolean(0);
  }
  return send_bytes(r, args[0], args[1], "append", zx_call(r, args[3], args + 2, 1));
}

static ZxValue append_record(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t argc) {
  (void)self;
  if (argc != 3) {
    return zx_boolean(0);
  }
  ZxValue bytes = zx_lua_text(r, args[2]);
  if (bytes.type != ZX_STRING || !bytes.heap->length || bytes.heap->length > 65536) {
    return zx_boolean(0);
  }
  return send_bytes(r, args[0], args[1], "record", bytes);
}

static ZxValue image_command(ZxRuntime *r, const char *op, const ZxValue *args,
                             size_t argc) {
  if (argc != 2) {
    return zx_void();
  }
  const char *names[] = {"id"};
  ZxValue id = field(r, args[1], "__ziranImage");
  return call(r, args[0], op, names, &id, 1);
}

static ZxValue finish_image(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t argc) {
  (void)self;
  return zx_boolean(image_command(r, "finish", args, argc).type != ZX_VOID);
}

static ZxValue poll_image(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t argc) {
  (void)self;
  ZxValue result = image_command(r, "poll", args, argc);
  ZxValue ready = result.type == ZX_VOID ? result : field(r, result, "ready");
  return zx_utf8(r, ready.type != ZX_BOOLEAN ? "failed"
                    : ready.number           ? "ready"
                                             : "pending");
}

static ZxValue cancel_image(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t argc) {
  (void)self;
  image_command(r, "cancel", args, argc);
  return zx_void();
}

typedef struct {
  ZxRuntime *runtime;
  ZxValue read;
  size_t size;
  size_t offset;
  size_t length;
  unsigned char bytes[4096];
} PhotoReader;

static const unsigned char *photo_read(void *context, size_t offset, size_t length) {
  PhotoReader *reader = context;
  if (offset >= reader->offset && offset - reader->offset <= reader->length &&
      length <= reader->length - (offset - reader->offset)) {
    return reader->bytes + (offset - reader->offset);
  }
  size_t span = reader->size - offset;
  if (span > sizeof reader->bytes) {
    span = sizeof reader->bytes;
  }
  ZxValue args[] = {zx_number((double)offset), zx_number((double)span)};
  ZxValue raw = zx_call(reader->runtime, reader->read, args, 2);
  if (raw.type != ZX_STRING || raw.heap->length != span) {
    return NULL;
  }
  for (size_t i = 0; i < span; i++) {
    if (raw.heap->text[i] > UINT8_MAX) {
      return NULL;
    }
    reader->bytes[i] = (unsigned char)raw.heap->text[i];
  }
  reader->offset = offset;
  reader->length = span;
  return reader->bytes;
}

static ZxValue photo_type(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t argc) {
  (void)self;
  if (argc != 2 || args[0].type != ZX_NUMBER || args[1].type != ZX_FUNCTION ||
      !(args[0].number >= 3 && args[0].number <= 67108864) ||
      floor(args[0].number) != args[0].number) {
    return zx_void();
  }
  PhotoReader reader = {.runtime = r, .read = args[1], .size = (size_t)args[0].number};
  ZxPhotoInput input = {.size = reader.size, .read = photo_read, .context = &reader};
  const char *mime = zx_photo_type_from(&input);
  return mime ? zx_utf8(r, mime) : zx_void();
}

void zx_graphics_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "graphics.beginImage", begin_image);
  zx_register_native(r, "graphics.beginChunk", begin_chunk);
  zx_register_native(r, "graphics.appendImage", append_image);
  zx_register_native(r, "graphics.appendRecordImage", append_record);
  zx_register_native(r, "graphics.finishImage", finish_image);
  zx_register_native(r, "graphics.pollImage", poll_image);
  zx_register_native(r, "graphics.cancelImage", cancel_image);
  zx_register_native(r, "graphics.photoType", photo_type);
}
