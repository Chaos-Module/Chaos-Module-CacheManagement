// SPDX-License-Identifier: Apache-2.0
// Standalone host test. All file operations are simulated in memory.
#include <assert.h>
#include <string.h>
#include "../src/main.c"

static unsigned removed, mode;
static int32_t fake(uint32_t owner, uint32_t op, cube_fs_request *r) {
  assert(owner == 1);
  if (op == CUBE_FS_REMOVE) {
    removed++;
    return 0;
  }
  assert(op == CUBE_FS_NEXT);
  if (root != 0) return -2;
  if (mode == 1 && r->offset) return 0;
  r->entry.kind = mode == 1 ? CUBE_DIRECTORY_FOLDER : CUBE_DIRECTORY_FILE;
  if (mode == 2 && r->offset >= 5) return 0;
  if (mode == 2) {
    const char *invalid[] = {".", "..", "../x", "", "link"};
    strcpy((char *)r->entry.name, invalid[r->offset]);
    if (r->offset == 4) r->entry.kind = 3;
  } else {
    strcpy((char *)r->entry.name, "x");
  }
  r->bytes = 1;
  return 1;
}

static void run(unsigned phase) {
  begin(phase);
  for (unsigned i = 0; i < 500 && state == phase; i++) next();
  assert(state != phase);
}

int main(void) {
  cube_scoped_host api = {.scoped_files = fake};
  cube_host_v1 *h = (void *)&api;
  h->owner = 1;
  host = h;
  run(SCAN);
  assert(total.count == 400 && partial == 1 && removed == 0);
  run(CLEAN);
  assert(removed == 400 && failed == 1);
  removed = 0;
  mode = 1;
  run(SCAN);
  assert(folders == 8 && partial == 1);
  run(CLEAN);
  assert(removed == 0 && failed == 1);
  mode = 2;
  run(CLEAN);
  assert(removed == 0 && failed == 4);
  assert(prefix((const uint8_t *)"Chaos-Rec-20261215-01.gif.part", "chaos-rec-"));
  return 0;
}
