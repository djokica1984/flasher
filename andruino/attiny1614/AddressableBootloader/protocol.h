#ifndef ANDRUINO_BOOT_PROTOCOL_H
#define ANDRUINO_BOOT_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#define BOOT_APP_START 0x1000U
#define BOOT_APP_END 0x4000U
#define BOOT_PAGE_SIZE 64U
#define BOOT_CHUNK_SIZE 16U
#define BOOT_LINE_SIZE 64U

typedef struct {
  uint16_t length;
  uint16_t received;
  uint32_t expected_crc;
  uint8_t page[BOOT_PAGE_SIZE];
  bool active;
} BootSession;

typedef struct {
  bool (*invalidate)(void);
  bool (*write_page)(uint16_t address, const uint8_t *page);
  uint8_t (*read_flash)(uint16_t address);
  bool (*commit)(uint16_t length, uint32_t crc);
  bool (*is_valid)(void);
} BootStorage;

uint16_t boot_crc16(const char *data, uint8_t length);
uint32_t boot_crc32_flash(const BootStorage *storage, uint16_t length);
void boot_session_init(BootSession *session);
bool boot_handle_line(BootSession *session, const BootStorage *storage,
                      uint8_t node, char *line, char *response, bool *restart);

#endif
