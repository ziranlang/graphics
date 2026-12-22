#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <ziran_value.h>

enum { APPEND_LIMIT = 32768 };

static zx_value field(zx_value value, const char *name) {
  return zxv_get(value, zxv_string(name));
}

static int is_object(zx_value value) {
  return !zxv_equal(value, zxv_null()) && !zxv_is_array(value) &&
         zxv_equal(zxv_typeof(value), zxv_string("object"));
}

static zx_value call(zx_value transport, const char *op, const char *const *names,
                     const zx_value *values, size_t count) {
  zx_value request = zxv_object();
  zxv_set(request, zxv_string("op"), zxv_string(op));
  for (size_t i = 0; i < count; i++) {
    zxv_set(request, zxv_string(names[i]), values[i]);
  }
  zx_value reply = zxv_call1(transport, zxv_json_stringify(request));
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  zx_value parsed = zxv_json_parse_safe(reply);
  if (!zxv_truth(field(parsed, "ok"))) {
    return zxv_undefined();
  }
  zx_value value = field(parsed, "value");
  return is_object(value) && zxv_equal(field(value, "error"), zxv_undefined())
             ? value
             : zxv_undefined();
}

zx_value zx_graphics_begin_image(zx_value transport, zx_value mime, zx_value size,
                                 zx_value hash, zx_value encoding, zx_value edge) {
  const char *names[] = {"mime", "size", "hash", "encoding", "edge"};
  zx_value values[] = {mime, size, hash, encoding, edge};
  zx_value result = call(transport, "begin", names, values, 5);
  if (zxv_equal(result, zxv_undefined())) {
    return result;
  }
  zx_value id = field(result, "id");
  if (!zxv_is_number(id)) {
    return zxv_undefined();
  }
  double number = zxv_as_number(id);
  if (!(number >= 1 && number <= INT32_MAX) || floor(number) != number) {
    return zxv_undefined();
  }
  zx_value image = zxv_object();
  zxv_set(image, zxv_string("__ziranImage"), id);
  zxv_set(image, zxv_string("mime"), mime);
  return image;
}

zx_value zx_graphics_begin_chunk(zx_value transport, zx_value image, zx_value chunk) {
  const char *names[] = {"id", "size", "address", "key", "aad"};
  zx_value values[] = {field(image, "__ziranImage"), field(chunk, "size"),
                       field(chunk, "address"), field(chunk, "key"),
                       field(chunk, "aad")};
  return zxv_boolean(
      !zxv_equal(call(transport, "chunk", names, values, 5), zxv_undefined()));
}

static zx_value send_bytes(zx_value transport, zx_value image, const char *op,
                           zx_value bytes) {
  const char *names[] = {"id", "bytes"};
  zx_value values[] = {field(image, "__ziranImage"), bytes};
  return zxv_boolean(
      !zxv_equal(call(transport, op, names, values, 2), zxv_undefined()));
}

zx_value zx_graphics_append_image(zx_value transport, zx_value image, zx_value bytes,
                                  zx_value encode) {
  if (!zxv_is_array(bytes) || !zxv_length(bytes) || zxv_length(bytes) > APPEND_LIMIT) {
    return zxv_boolean(0);
  }
  return send_bytes(transport, image, "append", zxv_call1(encode, bytes));
}

zx_value zx_graphics_append_record(zx_value transport, zx_value image, zx_value bytes) {
  if (!zxv_is_string(bytes) || !zxv_length(bytes) ||
      zxv_length(bytes) > APPEND_LIMIT * 2) {
    return zxv_boolean(0);
  }
  return send_bytes(transport, image, "record", bytes);
}

zx_value zx_graphics_append_file(zx_value transport, zx_value image, zx_value path) {
  const char *names[] = {"id", "path"};
  zx_value values[] = {field(image, "__ziranImage"), path};
  return zxv_boolean(
      zxv_is_string(path) && zxv_length(path) > 0 && zxv_length(path) <= 4096 &&
      !zxv_equal(call(transport, "file", names, values, 2), zxv_undefined()));
}

static zx_value image_command(zx_value transport, zx_value image, const char *op) {
  const char *names[] = {"id"};
  zx_value id = field(image, "__ziranImage");
  return call(transport, op, names, &id, 1);
}

zx_value zx_graphics_finish_image(zx_value transport, zx_value image) {
  return zxv_boolean(
      !zxv_equal(image_command(transport, image, "finish"), zxv_undefined()));
}

zx_value zx_graphics_poll_image(zx_value transport, zx_value image) {
  zx_value result = image_command(transport, image, "poll");
  if (!zxv_equal(result, zxv_undefined())) {
    zx_value ready = field(result, "ready");
    if (zxv_equal(zxv_typeof(ready), zxv_string("boolean"))) {
      return zxv_string(zxv_truth(ready) ? "ready" : "pending");
    }
  }
  return zxv_string("failed");
}

void zx_graphics_cancel_image(zx_value transport, zx_value image) {
  image_command(transport, image, "cancel");
}
