#include "protocol.h"

#include <stdio.h>
#include <string.h>

static bool hex_value(char c, uint8_t *value) {
  if (c >= '0' && c <= '9') *value = (uint8_t)(c - '0');
  else if (c >= 'A' && c <= 'F') *value = (uint8_t)(c - 'A' + 10);
  else return false;
  return true;
}

static bool parse_hex(const char *text, uint8_t count, uint32_t *value) {
  uint32_t result = 0;
  for (uint8_t i = 0; i < count; ++i) {
    uint8_t digit;
    if (!hex_value(text[i], &digit)) return false;
    result = (result << 4) | digit;
  }
  *value = result;
  return true;
}

uint16_t boot_crc16(const char *data, uint8_t length) {
  uint16_t crc = 0xffff;
  while (length--) {
    crc ^= (uint16_t)(uint8_t)*data++ << 8;
    for (uint8_t i = 0; i < 8; ++i)
      crc = crc & 0x8000 ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

uint32_t boot_crc32_flash(const BootStorage *storage, uint16_t length) {
  uint32_t crc = 0xffffffffUL;
  for (uint16_t i = 0; i < length; ++i) {
    crc ^= storage->read_flash((uint16_t)(BOOT_APP_START + i));
    for (uint8_t bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320UL : 0);
  }
  return crc ^ 0xffffffffUL;
}

void boot_session_init(BootSession *session) {
  memset(session, 0, sizeof(*session));
}

static void result(char *response, uint8_t node, const char *status, char operation) {
  snprintf(response, BOOT_LINE_SIZE, "B%u %s %c", node, status, operation);
}

bool boot_handle_line(BootSession *session, const BootStorage *storage,
                      uint8_t node, char *line, char *response, bool *restart) {
  size_t length = strlen(line);
  uint32_t received_crc;
  *restart = false;
  if (length < 9 || length >= BOOT_LINE_SIZE || line[0] != 'B' ||
      line[1] != (char)('0' + node) || line[2] != ' ' ||
      line[length - 5] != ' ' ||
      !parse_hex(line + length - 4, 4, &received_crc) ||
      boot_crc16(line, (uint8_t)(length - 5)) != received_crc)
    return false;

  char operation = line[3];
  line[length - 5] = '\0';
  if (operation == 'I' && length == 9) {
    snprintf(response, BOOT_LINE_SIZE, "B%u OK I %c",
             node, storage->is_valid() ? 'V' : 'I');
    return true;
  }
  if (operation == 'B' && length == 23 && line[4] == ' ' && line[9] == ' ') {
    uint32_t image_length, image_crc;
    if (!parse_hex(line + 5, 4, &image_length) ||
        !parse_hex(line + 10, 8, &image_crc) ||
        image_length == 0 || image_length > BOOT_APP_END - BOOT_APP_START ||
        image_length % BOOT_PAGE_SIZE != 0) {
      result(response, node, "ERR", operation);
      return true;
    }
    session->active = false;
    if (!storage->invalidate()) {
      result(response, node, "ERR", operation);
      return true;
    }
    session->length = (uint16_t)image_length;
    session->received = 0;
    session->expected_crc = image_crc;
    session->active = true;
    result(response, node, "OK", operation);
    return true;
  }
  if (operation == 'W' && length == 47 && line[4] == ' ' && line[9] == ' ') {
    uint32_t offset;
    if (!session->active || !parse_hex(line + 5, 4, &offset) ||
        offset != session->received || offset + BOOT_CHUNK_SIZE > session->length) {
      result(response, node, "ERR", operation);
      return true;
    }
    uint8_t chunk[BOOT_CHUNK_SIZE];
    for (uint8_t i = 0; i < BOOT_CHUNK_SIZE; ++i) {
      uint32_t byte;
      if (!parse_hex(line + 10 + 2 * i, 2, &byte)) {
        result(response, node, "ERR", operation);
        return true;
      }
      chunk[i] = (uint8_t)byte;
    }
    memcpy(session->page + (session->received % BOOT_PAGE_SIZE), chunk, BOOT_CHUNK_SIZE);
    uint16_t next = (uint16_t)(session->received + BOOT_CHUNK_SIZE);
    if (next % BOOT_PAGE_SIZE == 0 &&
        !storage->write_page((uint16_t)(BOOT_APP_START + next - BOOT_PAGE_SIZE), session->page)) {
      session->active = false;
      result(response, node, "ERR", operation);
      return true;
    }
    session->received = next;
    snprintf(response, BOOT_LINE_SIZE, "B%u OK W %04X", node, (unsigned int)next);
    return true;
  }
  if (operation == 'C' && length == 9) {
    if (!session->active || session->received != session->length ||
        (storage->read_flash(BOOT_APP_START) == 0xff &&
         storage->read_flash(BOOT_APP_START + 1) == 0xff) ||
        boot_crc32_flash(storage, session->length) != session->expected_crc ||
        !storage->commit(session->length, session->expected_crc)) {
      session->active = false;
      result(response, node, "ERR", operation);
      return true;
    }
    session->active = false;
    result(response, node, "OK", operation);
    *restart = true;
    return true;
  }
  result(response, node, "ERR", operation);
  return true;
}
