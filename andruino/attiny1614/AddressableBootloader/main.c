/* Experimental only: NVM, startup, and shared-bus behavior are unverified. */
#ifndef ANDRUINO_UNSAFE_EXPERIMENTAL_BOOT_BUILD
#error This incomplete bootloader is not safe to install
#endif

#include "protocol.h"

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <util/delay.h>

#if !defined(NODE_ADDRESS) || NODE_ADDRESS < 1 || NODE_ADDRESS > 7
#error NODE_ADDRESS must be between 1 and 7
#endif

#define META_LENGTH 240U
#define META_CRC 242U
#define META_VALID 246U
#define META_REQUEST 247U
#define VALID_MAGIC 0xa5U
#define REQUEST_MAGIC 0x42U
#define POC_BAUD 115200UL
#define POC_USART_BAUD 694U

static void nvm_wait(void) {
  while (NVMCTRL.STATUS & (NVMCTRL_FBUSY_bm | NVMCTRL_EEBUSY_bm)) {}
}

static uint8_t read_eeprom(uint8_t address) {
  nvm_wait();
  return *(volatile const uint8_t *)(MAPPED_EEPROM_START + address);
}

static bool write_eeprom(uint8_t address, uint8_t value) {
  nvm_wait();
  if (read_eeprom(address) == value) return true;
  *(volatile uint8_t *)(MAPPED_EEPROM_START + address) = value;
  _PROTECTED_WRITE_SPM(NVMCTRL.CTRLA, NVMCTRL_CMD_PAGEERASEWRITE_gc);
  nvm_wait();
  return !(NVMCTRL.STATUS & NVMCTRL_WRERROR_bm) && read_eeprom(address) == value;
}

static uint8_t read_flash(uint16_t address) {
  return *(volatile const uint8_t *)(MAPPED_PROGMEM_START + address);
}

static bool invalidate(void) {
  return write_eeprom(META_VALID, 0);
}

static bool write_page(uint16_t address, const uint8_t *page) {
  if (address < BOOT_APP_START || address > BOOT_APP_END - BOOT_PAGE_SIZE ||
      address % BOOT_PAGE_SIZE != 0) return false;
  nvm_wait();
  _PROTECTED_WRITE_SPM(NVMCTRL.CTRLA, NVMCTRL_CMD_PAGEBUFCLR_gc);
  nvm_wait();
  for (uint8_t i = 0; i < BOOT_PAGE_SIZE; ++i)
    *(volatile uint8_t *)(MAPPED_PROGMEM_START + address + i) = page[i];
  _PROTECTED_WRITE_SPM(NVMCTRL.CTRLA, NVMCTRL_CMD_PAGEERASEWRITE_gc);
  nvm_wait();
  if (NVMCTRL.STATUS & NVMCTRL_WRERROR_bm) return false;
  for (uint8_t i = 0; i < BOOT_PAGE_SIZE; ++i)
    if (read_flash((uint16_t)(address + i)) != page[i]) return false;
  return true;
}

static bool commit(uint16_t length, uint32_t crc) {
  if (!write_eeprom(META_LENGTH, (uint8_t)length) ||
      !write_eeprom(META_LENGTH + 1, (uint8_t)(length >> 8))) return false;
  for (uint8_t i = 0; i < 4; ++i)
    if (!write_eeprom((uint8_t)(META_CRC + i), (uint8_t)(crc >> (8 * i)))) return false;
  return write_eeprom(META_VALID, VALID_MAGIC);
}

static bool is_valid(void);
static const BootStorage storage = {
  invalidate, write_page, read_flash, commit, is_valid
};

static bool is_valid(void) {
  if (read_eeprom(META_VALID) != VALID_MAGIC) return false;
  uint16_t length = read_eeprom(META_LENGTH) | ((uint16_t)read_eeprom(META_LENGTH + 1) << 8);
  if (!length || length > BOOT_APP_END - BOOT_APP_START || length % BOOT_PAGE_SIZE)
    return false;
  uint32_t crc = 0;
  for (uint8_t i = 0; i < 4; ++i)
    crc |= (uint32_t)read_eeprom((uint8_t)(META_CRC + i)) << (8 * i);
  if (read_flash(BOOT_APP_START) == 0xff && read_flash(BOOT_APP_START + 1) == 0xff)
    return false;
  return boot_crc32_flash(&storage, length) == crc;
}

static void send_response(const char *response) {
  const char *start = response;
  uint8_t length = 0;
  while (response[length]) ++length;
  uint16_t crc = boot_crc16(response, length);
  _delay_ms(10);
  VPORTB.OUT |= PIN2_bm;
  VPORTB.DIR |= PIN2_bm;
  USART0.STATUS = USART_TXCIF_bm;
  USART0.CTRLB |= USART_TXEN_bm;
  while (*start) {
    while (!(USART0.STATUS & USART_DREIF_bm)) {}
    USART0.TXDATAL = (uint8_t)*start++;
  }
  while (!(USART0.STATUS & USART_DREIF_bm)) {}
  USART0.TXDATAL = ' ';
  for (int8_t shift = 12; shift >= 0; shift -= 4) {
    uint8_t digit = (crc >> shift) & 0x0f;
    while (!(USART0.STATUS & USART_DREIF_bm)) {}
    USART0.TXDATAL = digit < 10 ? (uint8_t)('0' + digit) : (uint8_t)('A' + digit - 10);
  }
  while (!(USART0.STATUS & USART_DREIF_bm)) {}
  USART0.TXDATAL = '\n';
  while (!(USART0.STATUS & USART_TXCIF_bm)) {}
  USART0.CTRLB &= (uint8_t)~USART_TXEN_bm;
  VPORTB.DIR &= (uint8_t)~PIN2_bm;
  VPORTB.OUT &= (uint8_t)~PIN2_bm;
}

static void start_application(uint8_t reset_flags) {
  TCB0.CTRLA = 0;
  USART0.CTRLB = 0;
  VPORTB.DIR &= (uint8_t)~(PIN2_bm | PIN3_bm);
  RSTCTRL.RSTFR = reset_flags;
  GPIOR0 = reset_flags;
  __asm__ __volatile__("jmp 0x1000");
  __builtin_unreachable();
}

int main(void) {
  cli();
  uint8_t reset_flags = RSTCTRL.RSTFR;
  PORTA.DIRSET = PIN5_bm;
  for (uint8_t flash = 0; flash < 3; ++flash) {
    PORTA.OUTTGL = PIN5_bm;
    _delay_ms(100);
  }
  __asm__ __volatile__("wdr");
  while (WDT.STATUS & WDT_SYNCBUSY_bm) {}
  _PROTECTED_WRITE(WDT.CTRLA, WDT_PERIOD_OFF_gc);
  while (WDT.STATUS & WDT_SYNCBUSY_bm) {}
  if (WDT.CTRLA != WDT_PERIOD_OFF_gc) {
    _PROTECTED_WRITE(RSTCTRL.SWRR, 1);
    for (;;) {}
  }
  _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB, 0);
  bool requested = read_eeprom(META_REQUEST) == REQUEST_MAGIC;
  if (requested && !write_eeprom(META_REQUEST, 0)) requested = true;

  VPORTB.DIR &= (uint8_t)~(PIN2_bm | PIN3_bm);
  VPORTB.OUT &= (uint8_t)~(PIN2_bm | PIN3_bm);
  PORTB.PIN3CTRL |= PORT_PULLUPEN_bm;
  PORTMUX.CTRLB &= (uint8_t)~PORTMUX_USART0_bm;
  VPORTB.OUT |= PIN2_bm;
  VPORTB.DIR |= PIN2_bm;
  USART0.CTRLB = 0;
  USART0.CTRLA = 0;
  USART0.CTRLC = USART_CHSIZE_8BIT_gc;
  USART0.BAUD = (uint16_t)POC_USART_BAUD;
  USART0.CTRLB = USART_RXEN_bm | USART_TXEN_bm;
  USART0.STATUS = USART_TXCIF_bm;
  for (uint8_t probe = 0; probe < 16; ++probe) {
    while (!(USART0.STATUS & USART_DREIF_bm)) {}
    USART0.TXDATAL = 0x55;
  }
  while (!(USART0.STATUS & USART_TXCIF_bm)) {}
  VPORTB.DIR &= (uint8_t)~PIN2_bm;
  VPORTB.OUT &= (uint8_t)~PIN2_bm;
  send_response("B1 HELLO");

  TCB0.CTRLB = TCB_CNTMODE_INT_gc;
  TCB0.CCMP = 7999;
  TCB0.INTFLAGS = TCB_CAPT_bm;
  TCB0.CTRLA = TCB_CLKSEL_CLKDIV2_gc | TCB_ENABLE_bm;

  BootSession session;
  boot_session_init(&session);
  char line[BOOT_LINE_SIZE];
  char response[BOOT_LINE_SIZE];
  uint8_t used = 0;
  bool overflow = false;
  uint16_t elapsed = 0;
  // POC: remain in the bootloader until an explicit addressed application
  // entry protocol is implemented. Do not silently start the application
  // because application validity metadata is not provisioned yet.
  bool hold = true;
  for (;;) {
    send_response("B1 HELLO");
    _delay_ms(250);
    if (TCB0.INTFLAGS & TCB_CAPT_bm) {
      TCB0.INTFLAGS = TCB_CAPT_bm;
      if (!hold && ++elapsed >= 2000) start_application(reset_flags);
    }
    if (!(USART0.STATUS & USART_RXCIF_bm)) continue;
    uint8_t flags = USART0.RXDATAH;
    char ch = (char)USART0.RXDATAL;
    if (flags & (USART_FERR_bm | USART_BUFOVF_bm | USART_PERR_bm)) overflow = true;
    if (ch == '\r') continue;
    if (ch != '\n') {
      if ((size_t)used + 1 < sizeof(line)) line[used++] = ch;
      else overflow = true;
      continue;
    }
    line[used] = '\0';
    bool restart = false;
    if (!overflow && boot_handle_line(&session, &storage, NODE_ADDRESS, line, response, &restart)) {
      hold = true;
      send_response(response);
      if (restart) _PROTECTED_WRITE(RSTCTRL.SWRR, 1);
    }
    used = 0;
    overflow = false;
  }
}
