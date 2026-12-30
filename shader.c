#include "shader.h"
#include <zx.h>

/* ZX strings may contain a NUL. Never validate only the prefix of a source. */
static char *shader_text(Value value) {
  if (!zxv_is_string(value)) {
    return NULL;
  }
  int n = zx_length(value);
  for (int i = 0; i < n; ++i) {
    if (!zx_char_code(value, i)) {
      return NULL;
    }
  }
  return zxv_utf8(value);
}

static Value shader_check(Value diagnostics, Value args) {
  char *input[4] = {0};
  char error[512];
  int count = 0;
  for (; count < 4; ++count) {
    input[count] = shader_text(zx_get(args, count));
    if (!input[count]) {
      break;
    }
  }
  int valid =
      count == 4
          ? zs_validate(input[0], input[1], input[2], input[3], error, sizeof error)
          : zs_error(error, sizeof error, "Expected four strings without NUL");
  for (int i = 0; i < count; ++i) {
    free(input[i]);
  }
  return zxv_truth(diagnostics) ? zxv_string(error) : zx_bool(valid);
}

/* Program IDs belong to the caller's window. Keep the driver diagnostic intact.
 * A WebGPU submission succeeds before asynchronous pipeline compilation. */
static Value shader_program(Value drop, Value args) {
  Value id = zx_get(args, 0);
  if (!zxv_is_number(id)) {
    return zx("Expected positive program ID");
  }
  double n = zxv_as_number(id);
  if (!(n > 0 && n <= INT_MAX) || n != (int)n) {
    return zx("Expected positive program ID");
  }
  Value data = zx_null();
  if (!zxv_truth(drop)) {
    char *language = shader_text(zx_get(args, 1));
    char *vertex = shader_text(zx_get(args, 2));
    char *fragment = shader_text(zx_get(args, 3));
    char error[512];
    int ok = zs_validate(language, vertex, "vertex", "main", error, sizeof error) &&
             zs_validate(language, fragment, "fragment", "main", error, sizeof error);
    int size = 0;
    char *packet = ok ? zs_program_bytes(vertex, fragment, &size) : NULL;
    free(language);
    free(vertex);
    free(fragment);
    if (!packet) {
      return zxv_string(ok ? "Cannot allocate shader program" : error);
    }
    data = zxv_units_from((const unsigned short *)packet, size / 2);
    free(packet);
  }
  Value request = zx_array();
  zx_set(request, 0, "gpuProgram");
  zx_set(request, 1, id);
  zx_set(request, 2, 0);
  zx_set(request, 3, data);
  Value reply = zxv_call1(zxv_value_service("host"), request);
  if (zxv_is_string(reply) && zx_length(reply)) {
    return reply;
  }
  return zxv_equal(reply, zx_bool(1)) ? zx("") : zx("GPU program request failed");
}

static void zx_module_init(void) {
  zxv_type_source("export declare const submitShaderProgram: (id: number, language: "
                  "string, vertex: string, fragment: string) => string;\n"
                  "export declare const dropShaderProgram: (id: number) => string;\n"
                  "export declare const validateShader: (language: string, source: "
                  "string, stage: string, entry: string) => boolean;\n"
                  "export declare const shaderDiagnostic: (language: string, source: "
                  "string, stage: string, entry: string) => string;\n");
  zxv_export("submitShaderProgram", zxv_bind(shader_program, zx_bool(0)));
  zxv_export("dropShaderProgram", zxv_bind(shader_program, zx_bool(1)));
  zxv_export("validateShader", zxv_bind(shader_check, zx_bool(0)));
  zxv_export("shaderDiagnostic", zxv_bind(shader_check, zx_bool(1)));
}
