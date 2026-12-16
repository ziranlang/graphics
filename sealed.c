#include "signature.h"
#include "zx/json.h"
#ifdef __EMSCRIPTEN__
#include "platform/web/service.h"
#include <emscripten.h>
#include <uchar.h>
#else
#include "services.h"
#endif
#include <limits.h>
#include <math.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <stdlib.h>
#include <string.h>

enum {
  TAG = 16,
  HASH = 32,
  PART = 32768,
  LIMIT = 64 * 1024 * 1024,
  POOL_BYTES = 96 * 1024 * 1024,
  THUMBNAIL_EDGE = 512,
  IMAGE_SLOTS = 7,
  SEALED = 16777216 + TAG,
  REQUEST_UNITS = PART * 2 + 256
};

static const char generic_mime[] = "application/octet-stream";

typedef struct {
  unsigned char *bytes;
  unsigned char hash[HASH], address[HASH], key[HASH], aad[128];
  size_t size, written, chunk, received, aad_size;
  const char *mime;
  int id, edge, ready, decoded, sealed;
} Image;

typedef struct {
#ifdef __EMSCRIPTEN__
  uint16_t reply[64];
#else
  ZxRuntime *runtime;
  int base;
#endif
  int next;
  Image images[IMAGE_SLOTS];
} ImagePool;

#ifdef __EMSCRIPTEN__
static ImagePool *web_pool;
extern void zx_graphics_adapter_decode(int id, const char *mime,
                                       const unsigned char *bytes, size_t length);
extern void zx_graphics_adapter_drop(int id);
#endif

static ZxValue field(ZxRuntime *runtime, ZxValue value, const char *name) {
  return value.type == ZX_OBJECT ? zx_get(runtime, value, zx_utf8(runtime, name))
                                 : zx_void();
}

static int text(ZxValue value, const char *expected) {
  if (value.type != ZX_STRING || value.heap->length != strlen(expected)) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (value.heap->text[i] != (unsigned char)expected[i]) {
      return 0;
    }
  }
  return 1;
}

static size_t size_field(ZxValue value, size_t limit) {
  return value.type == ZX_NUMBER && value.number > 0 && value.number <= limit &&
                 floor(value.number) == value.number
             ? (size_t)value.number
             : 0;
}

static int digit(unsigned c) {
  if (c >= '0' && c <= '9') {
    return (int)(c - '0');
  }
  return c >= 'a' && c <= 'f' ? (int)(c - 'a' + 10) : -1;
}

static int hex(ZxValue value, unsigned char *bytes, size_t length) {
  if (value.type != ZX_STRING || value.heap->length != length * 2) {
    return 0;
  }
  for (size_t i = 0; i < length; i++) {
    int a = digit(value.heap->text[i * 2]), b = digit(value.heap->text[i * 2 + 1]);
    if (a < 0 || b < 0) {
      return 0;
    }
    bytes[i] = (unsigned char)(a * 16 + b);
  }
  return 1;
}

static const char *mime_type(ZxValue value) {
  static const char *const allowed[] = {"image/png", "image/jpeg", "image/webp",
                                        "image/gif", "image/avif", "image/svg+xml",
                                        generic_mime};
  for (size_t i = 0; i < sizeof allowed / sizeof *allowed; i++) {
    if (text(value, allowed[i])) {
      return allowed[i];
    }
  }
  return NULL;
}

static void clear_bytes(Image *image) {
  if (image->bytes) {
    OPENSSL_clear_free(image->bytes, image->written + image->received);
    image->bytes = NULL;
  }
}

static void clear(Image *image) {
  clear_bytes(image);
#ifdef __EMSCRIPTEN__
  if (image->ready) {
    zx_graphics_adapter_drop(image->id);
  }
#endif
  OPENSSL_cleanse(image->key, sizeof image->key);
  image->size = image->written = image->chunk = image->received = 0;
  image->id = image->edge = image->ready = image->decoded = 0;
}

static int digest(const unsigned char *bytes, size_t size,
                  const unsigned char expected[HASH]) {
  unsigned char hash[HASH];
  unsigned length = 0;
  return EVP_Digest(bytes, size, hash, &length, EVP_sha256(), NULL) == 1 &&
         length == HASH && CRYPTO_memcmp(expected, hash, HASH) == 0;
}

static int open_chunk(Image *image) {
  unsigned char *bytes = image->bytes + image->written;
  int plain = (int)image->chunk - TAG, n = 0;
  unsigned char nonce[12] = {0}, final[TAG];
  if (!digest(bytes, image->chunk, image->address)) {
    return 0;
  }
  EVP_CIPHER_CTX *cipher = EVP_CIPHER_CTX_new();
  int ok =
      cipher &&
      EVP_DecryptInit_ex(cipher, EVP_chacha20_poly1305(), NULL, image->key, nonce) ==
          1 &&
      EVP_DecryptUpdate(cipher, NULL, &n, image->aad, (int)image->aad_size) == 1 &&
      EVP_CIPHER_CTX_ctrl(cipher, EVP_CTRL_AEAD_SET_TAG, TAG, bytes + plain) == 1 &&
      EVP_DecryptUpdate(cipher, bytes, &n, bytes, plain) == 1 && n == plain &&
      EVP_DecryptFinal_ex(cipher, final, &n) == 1 && n == 0;
  EVP_CIPHER_CTX_free(cipher);
  OPENSSL_cleanse(final, sizeof final);
  OPENSSL_cleanse(image->key, sizeof image->key);
  if (ok) {
    OPENSSL_cleanse(bytes + plain, TAG);
    image->written += (size_t)plain;
    image->chunk = image->received = 0;
  }
  return ok;
}

static Image *find_image(ImagePool *pool, int id) {
  for (int i = 0; id > 0 && i < IMAGE_SLOTS; i++) {
    if (pool->images[i].id == id) {
      return &pool->images[i];
    }
  }
  return NULL;
}

#ifdef __EMSCRIPTEN__
static Image *decoding(int id) {
  Image *image = web_pool ? find_image(web_pool, id) : NULL;
  return image && image->ready && !image->decoded ? image : NULL;
}

// Zero keeps the original dimensions. Positive results pack the resize dimensions.
EMSCRIPTEN_KEEPALIVE int zx_graphics_web_dimensions(int id, int width, int height) {
  Image *image = decoding(id);
  if (!image) {
    return -1;
  }
  if (width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
      width * height > 16777216) {
    image->decoded = -1;
    return -1;
  }
  int longest = width > height ? width : height;
  if (!image->edge || longest <= image->edge) {
    return 0;
  }
  int w = (width * image->edge + longest / 2) / longest;
  int h = (height * image->edge + longest / 2) / longest;
  return ((w ? w : 1) << 16) | (h ? h : 1);
}

EMSCRIPTEN_KEEPALIVE int zx_graphics_web_ready(int id, int opened) {
  Image *image = decoding(id);
  if (!image) {
    return 0;
  }
  image->decoded = opened ? 1 : -1;
  return 1;
}
#else
static int load(void *state, int id, const unsigned char **bytes, size_t *length,
                const char **mime, int *edge) {
  Image *image = find_image(state, id);
  if (!image || !image->ready || image->decoded < 0) {
    return 0;
  }
  *bytes = image->bytes;
  *length = image->size;
  *mime = image->mime;
  *edge = image->edge;
  return 1;
}

static void result(void *state, int id, int opened) {
  Image *image = find_image(state, id);
  if (image && image->ready) {
    image->decoded = opened ? 1 : -1;
  }
}
#endif

static void dispose(void *state) {
#ifdef __EMSCRIPTEN__
  (void)state;
  ImagePool *pool = web_pool;
#else
  ImagePool *pool = state;
#endif
  for (int i = 0; i < IMAGE_SLOTS; i++) {
    clear(&pool->images[i]);
  }
#ifdef __EMSCRIPTEN__
  web_pool = NULL;
#else
  zx_image_provider_close(pool->runtime, pool);
#endif
  free(pool);
}

static int start_chunk(ZxRuntime *runtime, Image *image, ZxValue q) {
  size_t size = size_field(field(runtime, q, "size"), SEALED);
  ZxValue aad = field(runtime, q, "aad");
  if (image->chunk || size <= TAG || size - TAG > image->size - image->written ||
      aad.type != ZX_STRING || !aad.heap->length ||
      aad.heap->length > sizeof image->aad ||
      !hex(field(runtime, q, "address"), image->address, HASH) ||
      !hex(field(runtime, q, "key"), image->key, HASH)) {
    return 0;
  }
  for (size_t i = 0; i < aad.heap->length; i++) {
    if (aad.heap->text[i] < 32 || aad.heap->text[i] > 126) {
      return 0;
    }
    image->aad[i] = (unsigned char)aad.heap->text[i];
  }
  image->aad_size = aad.heap->length;
  image->chunk = size;
  return 1;
}

static Image *reserve(ImagePool *pool, size_t size, int edge) {
  size_t used = 0;
  int originals = 0, thumbnails = 0;
  Image *slot = NULL;
  for (int i = 0; i < IMAGE_SLOTS; i++) {
    Image *image = &pool->images[i];
    if (!image->id) {
      slot = image;
    } else {
      used += image->size;
      originals += image->edge == 0;
      thumbnails += image->edge != 0;
    }
  }
#ifdef __EMSCRIPTEN__
  const int last = INT_MAX;
#else
  const int last = ZX_IMAGE_SPAN - 1;
#endif
  if (!slot || pool->next == last || size > POOL_BYTES - used ||
      (edge == 0 && originals) || (edge != 0 && thumbnails == IMAGE_SLOTS - 1)) {
    return NULL;
  }
  return slot;
}

static ZxValue call(ZxRuntime *runtime, void *state, ZxValue input) {
  ImagePool *pool = state;
  if (input.type != ZX_STRING || input.heap->length > REQUEST_UNITS) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  ZxValue parsed = zx_json_parse(runtime, input, 1),
          q = field(runtime, parsed, "value");
#ifdef __EMSCRIPTEN__
  if (!zx_truth(field(runtime, parsed, "ok"))) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
#endif
  ZxValue op = field(runtime, q, "op");
  if (text(op, "begin")) {
    const char *mime = mime_type(field(runtime, q, "mime"));
    size_t size = size_field(field(runtime, q, "size"), LIMIT);
    ZxValue encoding = field(runtime, q, "encoding");
    ZxValue max_edge = field(runtime, q, "edge");
    size_t edge = size_field(max_edge, THUMBNAIL_EDGE);
    int sealed = text(encoding, "sealed");
    unsigned char hash[HASH];
    if (!mime || !size || (!sealed && !text(encoding, "record")) ||
        (max_edge.type != ZX_VOID &&
         (max_edge.type != ZX_NUMBER || (max_edge.number != 0 && !edge))) ||
        !hex(field(runtime, q, "hash"), hash, HASH)) {
      return zx_utf8(runtime, "{\"error\":\"request\"}");
    }
    Image *image = reserve(pool, size, (int)edge);
    if (!image) {
      return zx_utf8(runtime, "{\"error\":\"busy\"}");
    }
#ifdef __EMSCRIPTEN__
    int id = ++pool->next;
#endif
    image->bytes = OPENSSL_malloc(size + TAG);
    if (!image->bytes) {
      return zx_utf8(runtime, "{\"error\":\"memory\"}");
    }
    image->size = size;
    image->mime = mime;
    image->sealed = sealed;
#ifdef __EMSCRIPTEN__
    image->id = id;
#else
    image->id = pool->base + ++pool->next;
#endif
    image->edge = (int)edge;
    memcpy(image->hash, hash, sizeof hash);
    char answer[60];
    snprintf(answer, sizeof answer, "{\"id\":%d}", image->id);
    return zx_utf8(runtime, answer);
  }

  Image *image = find_image(pool, (int)size_field(field(runtime, q, "id"), INT_MAX));
  if (!image) {
    return zx_utf8(runtime, "{\"error\":\"unknown\"}");
  }
  if (text(op, "cancel")) {
    clear(image);
    return zx_utf8(runtime, "{}");
  }
  if (text(op, "poll")) {
    if (image->decoded < 0) {
      clear(image);
      return zx_utf8(runtime, "{\"error\":\"decode\"}");
    }
    return zx_utf8(runtime, image->decoded ? "{\"ready\":true}" : "{\"ready\":false}");
  }
  if (image->ready) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  if (image->sealed && text(op, "chunk") && start_chunk(runtime, image, q)) {
    return zx_utf8(runtime, "{}");
  }
  if (image->sealed && text(op, "append")) {
    ZxValue bytes = field(runtime, q, "bytes");
    size_t size = bytes.type == ZX_STRING ? bytes.heap->length / 2 : 0;
    if (size && size <= PART && size <= image->chunk - image->received) {
      unsigned char *out = image->bytes + image->written + image->received;
      image->received += size;
      if (hex(bytes, out, size) &&
          (image->received < image->chunk || open_chunk(image))) {
        return zx_utf8(runtime, "{}");
      }
    }
  }
  if (!image->sealed && text(op, "record")) {
    ZxValue bytes = field(runtime, q, "bytes");
    size_t size = bytes.type == ZX_STRING ? bytes.heap->length / 2 : 0;
    if (size && size <= PART && size <= image->size - image->written) {
      unsigned char *out = image->bytes + image->written;
      image->written += size;
      if (hex(bytes, out, size)) {
        return zx_utf8(runtime, "{}");
      }
    }
  }
  if (text(op, "finish") && !image->chunk && image->written == image->size &&
      digest(image->bytes, image->size, image->hash)) {
    const char *type = zx_image_type(image->bytes, image->size);
    if (type && (image->mime == generic_mime || !strcmp(image->mime, type))) {
      image->mime = type;
      image->ready = 1;
#ifdef __EMSCRIPTEN__
      zx_graphics_adapter_decode(image->id, type, image->bytes, image->size);
      clear_bytes(image);
#endif
      return zx_utf8(runtime, "{\"ready\":false}");
    }
  }
  clear(image);
  return zx_utf8(runtime, "{\"error\":\"content\"}");
}

#ifdef __EMSCRIPTEN__
static ptrdiff_t web_call(void *state, ptrdiff_t length, const uint16_t **output) {
  (void)state;
  ImagePool *pool = web_pool;
  if (!pool) {
    static const char16_t unavailable[] = u"{\"error\":\"unavailable\"}";
    *output = unavailable;
    return sizeof unavailable / sizeof *unavailable - 1;
  }
  if (length <= 0 || length > REQUEST_UNITS) {
    static const char16_t request_error[] = u"{\"error\":\"request\"}";
    *output = request_error;
    return sizeof request_error / sizeof *request_error - 1;
  }
  uint16_t *units = malloc((size_t)length * sizeof *units);
  if (!units) {
    zx_error("cannot allocate image request");
  }
  ZxRuntime codec = {0};
  zx_web_request_units(0, (size_t)length, units);
  ZxValue input = zx_string(&codec, units, (size_t)length);
  free(units);
  ZxValue reply = call(&codec, pool, input);
  size_t size = reply.heap->length;
  memcpy(pool->reply, reply.heap->text, size * sizeof *pool->reply);
  zx_dispose(&codec);
  *output = pool->reply;
  return (ptrdiff_t)size;
}

void zx_graphics_web_register(ZxRuntime *runtime, void *platform) {
  (void)runtime;
  (void)platform;
  web_pool = calloc(1, sizeof *web_pool);
  if (!web_pool) {
    zx_error("cannot allocate sealed image state");
  }
  zx_web_register_service("graphics", web_call, dispose, NULL);
}
#else
void zx_graphics_prepare(ZxRuntime *runtime, void *platform) {
  (void)platform;
  ImagePool *pool = calloc(1, sizeof *pool);
  if (!pool) {
    zx_error("cannot allocate sealed image state");
  }
  pool->runtime = runtime;
  pool->base = zx_image_provider(runtime, load, result, pool);
  zx_register_service(runtime, "graphics", call, pool, dispose);
}
#endif
