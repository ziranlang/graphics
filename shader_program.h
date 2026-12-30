#ifndef ZIRAN_SHADER_PROGRAM_H
#define ZIRAN_SHADER_PROGRAM_H

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* gpuProgram consumes two UTF-8 sources separated by NUL. The host channel
 * transports pairs of bytes as text units. Pad only an odd packet, using
 * whitespace so that the fragment source remains valid in both languages. */
static inline char *zs_program_bytes(const char *vertex, const char *fragment,
                                     int *size) {
  *size = 0;
  if (!vertex || !fragment || !*vertex || !*fragment) {
    return NULL;
  }
  size_t v = strlen(vertex), f = strlen(fragment);
  if (v > INT_MAX - 2 || f > INT_MAX - 2 - v) {
    return NULL;
  }
  int length = (int)(v + 1 + f);
  char *packet = malloc(length + (length & 1));
  if (!packet) {
    return NULL;
  }
  memcpy(packet, vertex, v + 1);
  memcpy(packet + v + 1, fragment, f);
  if (length & 1) {
    packet[length++] = '\n';
  }
  *size = length;
  return packet;
}
#endif
