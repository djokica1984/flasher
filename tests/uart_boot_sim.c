#include "../andruino/attiny1614/AddressableBootloader/protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t flash[BOOT_APP_END];
static bool valid;
static BootSession session;

static bool invalidate(void) { valid = false; return true; }
static bool write_page(uint16_t address, const uint8_t *page) {
  if (address < BOOT_APP_START || address > BOOT_APP_END - BOOT_PAGE_SIZE) return false;
  memcpy(flash + address, page, BOOT_PAGE_SIZE);
  return true;
}
static uint8_t read_flash(uint16_t address) { return flash[address]; }
static bool commit(uint16_t length, uint32_t crc) {
  (void)length;
  (void)crc;
  valid = true;
  return true;
}
static bool is_valid(void) { return valid; }
static const BootStorage storage = {
  invalidate, write_page, read_flash, commit, is_valid
};

void sim_init(void) {
  memset(flash, 0xff, sizeof(flash));
  valid = false;
  boot_session_init(&session);
}

bool sim_send(char *line, char *response, bool *restart) {
  return boot_handle_line(&session, &storage, 1, line, response, restart);
}

bool sim_valid(void) { return valid; }
uint8_t sim_read(uint16_t offset) { return flash[BOOT_APP_START + offset]; }

int main(void) {
  char line[BOOT_LINE_SIZE];
  char response[BOOT_LINE_SIZE];
  bool restart;
  sim_init();
  while (fgets(line, sizeof(line), stdin)) {
    line[strcspn(line, "\n")] = '\0';
    if (strcmp(line, "@VALID") == 0) printf("%u\n", sim_valid());
    else if (strncmp(line, "@READ ", 6) == 0) {
      unsigned long offset = strtoul(line + 6, NULL, 10);
      if (offset >= BOOT_APP_END - BOOT_APP_START) return 1;
      printf("%u\n", sim_read((uint16_t)offset));
    } else if (sim_send(line, response, &restart)) puts(response);
    else puts("NO RESPONSE");
    fflush(stdout);
  }
  return 0;
}
