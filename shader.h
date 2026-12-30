#ifndef ZIRAN_SHADER_H
#define ZIRAN_SHADER_H

#include "shader_program.h"
#include "glsl.h"
#include "wgsl.h"

static inline int zs_error(char *error, int capacity, const char *message) {
  if (error && capacity > 0) {
    int i = 0;
    while (i < capacity - 1 && message[i]) {
      error[i] = message[i];
      ++i;
    }
    error[i] = 0;
  }
  return 0;
}

/* Validate a module or a specific pipeline entry. No implicit language choice. */
static inline int zs_validate(const char *language, const char *source,
                              const char *stage, const char *entry, char *error,
                              int capacity) {
  if (!language || !source || !stage || !entry) {
    return zs_error(error, capacity, "Missing shader argument");
  }
  if ((!*stage) != (!*entry)) {
    return zs_error(error, capacity, "Specify both stage and entry point");
  }
  int glsl = !strcmp(language, "glsl");
  if (!glsl && strcmp(language, "wgsl")) {
    return zs_error(error, capacity, "Expected wgsl or glsl");
  }
  if (*stage && strcmp(stage, "vertex") && strcmp(stage, "fragment") &&
      strcmp(stage, "compute") &&
      !(glsl && (!strcmp(stage, "geometry") || !strcmp(stage, "tess_control") ||
                 !strcmp(stage, "tess_evaluation")))) {
    return zs_error(error, capacity, "Unknown shader stage");
  }
  char diagnostic[512] = {0};
  int ok = glsl ? zs_glsl(source, stage, entry, diagnostic, sizeof diagnostic)
                : zs_wgsl(source, stage, entry, diagnostic, sizeof diagnostic);
  if (!ok) {
    return zs_error(error, capacity, *diagnostic ? diagnostic : "Invalid shader");
  }
  if (error && capacity > 0) {
    *error = 0;
  }
  return 1;
}
#endif
