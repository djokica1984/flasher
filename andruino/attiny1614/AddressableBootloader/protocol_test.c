#include "protocol.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t flash[BOOT_APP_END];
static bool valid, fail_invalidate, fail_write, fail_commit;
static unsigned writes;

static bool invalidate(void) {
  if (fail_invalidate) return false;
  valid = false;
  return true;
}

static bool write_page(uint16_t address, const uint8_t *page) {
  assert(address >= BOOT_APP_START && address <= BOOT_APP_END - BOOT_PAGE_SIZE);
  assert(address % BOOT_PAGE_SIZE == 0);
  if (fail_write) return false;
  memcpy(flash + address, page, BOOT_PAGE_SIZE);
  ++writes;
  return true;
}

static uint8_t read_flash(uint16_t address) {
  assert(address >= BOOT_APP_START && address < BOOT_APP_END);
  return flash[address];
}

static bool commit(uint16_t length, uint32_t crc) {
  (void)length;
  (void)crc;
  if (fail_commit) return false;
  valid = true;
  return true;
}

static bool is_valid(void) { return valid; }
static const BootStorage storage = {
  invalidate, write_page, read_flash, commit, is_valid
};

static bool send(BootSession *session, const char *prefix, char *response, bool *restart) {
  char frame[BOOT_LINE_SIZE];
  int count = snprintf(frame, sizeof(frame), "%s %04X", prefix,
                       (unsigned)boot_crc16(prefix, (uint8_t)strlen(prefix)));
  assert(count > 0 && (size_t)count < sizeof(frame));
  return boot_handle_line(session, &storage, 1, frame, response, restart);
}

static void reset_fixture(BootSession *session) {
  memset(flash, 0xff, sizeof(flash));
  valid = true;
  fail_invalidate = fail_write = fail_commit = false;
  writes = 0;
  boot_session_init(session);
}

static void begin(BootSession *session, uint32_t crc, char *response, bool *restart) {
  char prefix[32];
  snprintf(prefix, sizeof(prefix), "B1 B 0040 %08lX", (unsigned long)crc);
  assert(send(session, prefix, response, restart));
}

static void chunk(BootSession *session, unsigned offset, char *response, bool *restart) {
  char prefix[48];
  snprintf(prefix, sizeof(prefix), "B1 W %04X 000102030405060708090A0B0C0D0E0F", offset);
  assert(send(session, prefix, response, restart));
}

static uint32_t image_crc(void) {
  for (unsigned i = 0; i < BOOT_PAGE_SIZE; ++i)
    flash[BOOT_APP_START + i] = (uint8_t)(i % BOOT_CHUNK_SIZE);
  uint32_t crc = boot_crc32_flash(&storage, BOOT_PAGE_SIZE);
  memset(flash + BOOT_APP_START, 0xff, BOOT_PAGE_SIZE);
  return crc;
}

int main(void) {
  BootSession session;
  char response[BOOT_LINE_SIZE];
  bool restart;

  assert(boot_crc16("123456789", 9) == 0x29b1);
  reset_fixture(&session);
  memcpy(flash + BOOT_APP_START, "123456789", 9);
  assert(boot_crc32_flash(&storage, 9) == 0xcbf43926UL);
  uint32_t crc = image_crc();
  assert(send(&session, "B1 I", response, &restart));
  assert(strcmp(response, "B1 OK I V") == 0 && !restart);
  assert(!send(&session, "B2 I", response, &restart));
  char bad_crc[] = "B1 I 0000";
  assert(!boot_handle_line(&session, &storage, 1, bad_crc, response, &restart));
  assert(send(&session, "B1 B 0000 00000000", response, &restart));
  assert(strcmp(response, "B1 ERR B") == 0 && valid);
  assert(send(&session, "B1 B 3040 00000000", response, &restart));
  assert(strcmp(response, "B1 ERR B") == 0 && valid);
  assert(send(&session, "B1 B 0041 00000000", response, &restart));
  assert(strcmp(response, "B1 ERR B") == 0 && valid);

  fail_invalidate = true;
  begin(&session, crc, response, &restart);
  assert(strcmp(response, "B1 ERR B") == 0 && valid && !session.active);
  fail_invalidate = false;
  begin(&session, crc, response, &restart);
  assert(strcmp(response, "B1 OK B") == 0 && !valid && session.active);
  chunk(&session, 16, response, &restart);
  assert(strcmp(response, "B1 ERR W") == 0 && session.received == 0);
  assert(send(&session, "B1 W 0000 000102030405060708090A0B0C0D0E0G", response, &restart));
  assert(strcmp(response, "B1 ERR W") == 0 && session.received == 0);
  chunk(&session, 0, response, &restart);
  assert(strcmp(response, "B1 OK W 0010") == 0 && session.received == 16);
  chunk(&session, 0, response, &restart);
  assert(strcmp(response, "B1 ERR W") == 0 && session.received == 16);
  assert(send(&session, "B1 C", response, &restart));
  assert(strcmp(response, "B1 ERR C") == 0 && !valid && !restart);

  begin(&session, crc, response, &restart);
  for (unsigned offset = 0; offset < BOOT_PAGE_SIZE; offset += BOOT_CHUNK_SIZE)
    chunk(&session, offset, response, &restart);
  assert(writes == 1 && session.received == BOOT_PAGE_SIZE && !valid);
  assert(send(&session, "B1 C", response, &restart));
  assert(strcmp(response, "B1 OK C") == 0 && valid && restart);

  reset_fixture(&session);
  begin(&session, crc, response, &restart);
  for (unsigned offset = 0; offset < BOOT_PAGE_SIZE; offset += BOOT_CHUNK_SIZE) {
    if (offset == 48) fail_write = true;
    chunk(&session, offset, response, &restart);
  }
  assert(strcmp(response, "B1 ERR W") == 0 && !valid && !session.active);
  boot_session_init(&session);
  assert(!valid && !session.active);

  reset_fixture(&session);
  begin(&session, crc ^ 1, response, &restart);
  for (unsigned offset = 0; offset < BOOT_PAGE_SIZE; offset += BOOT_CHUNK_SIZE)
    chunk(&session, offset, response, &restart);
  assert(send(&session, "B1 C", response, &restart));
  assert(strcmp(response, "B1 ERR C") == 0 && !valid && !restart);

  reset_fixture(&session);
  begin(&session, crc, response, &restart);
  for (unsigned offset = 0; offset < BOOT_PAGE_SIZE; offset += BOOT_CHUNK_SIZE)
    chunk(&session, offset, response, &restart);
  fail_commit = true;
  assert(send(&session, "B1 C", response, &restart));
  assert(strcmp(response, "B1 ERR C") == 0 && !valid && !restart);
  puts("protocol tests passed");
  return 0;
}
