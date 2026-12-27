#pragma once
#include <cstdint>
struct FakeUsart { uint8_t CTRLB = 0; };
struct FakeReset { uint8_t SWRR = 0; };
extern FakeUsart USART0;
extern FakeReset RSTCTRL;
#define USART_TXEN_bm 0x40
#define _PROTECTED_WRITE(reg, value) ((reg) = (value))
