#include "../shader_program.h"
#include <assert.h>

int main(void) {
  int n;
  assert(!zs_program_bytes(NULL, "f", &n) && n == 0);
  assert(!zs_program_bytes("v", "", &n) && n == 0);
  char *packet = zs_program_bytes("v", "f", &n);
  assert(n == 4 && !memcmp(packet, "v\0f\n", 4));
  free(packet);
  packet = zs_program_bytes("v", "ff", &n);
  assert(n == 4 && !memcmp(packet, "v\0ff", 4));
  free(packet);
  return 0;
}
