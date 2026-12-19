/*
 * sys.cpp
 *
 * Created: 02-10-2018 13:07:52
 *  Author: JMR_2
 */

#include <avr/io.h>
#include <avr/interrupt.h>
#include "sys.h"
#include "dbg.h"
#ifdef EXTERNAL_HV_RECOVERY
#include <util/delay.h>
#include "UPDI_lo_lvl.h"
#endif
#include <stdio.h>
#include <string.h>

#ifdef EXTERNAL_HV_RECOVERY
namespace {
  void setExternalControl(volatile uint8_t& port, volatile uint8_t& ddr,
                          uint8_t pin, bool active, bool activeHigh) {
    const uint8_t mask = 1 << pin;
    if (active == activeHigh) {
      port |= mask;
    } else {
      port &= ~mask;
    }
    ddr |= mask;
  }

  void setUpdiHigh() {
    PORT(UPDI_PORT) |= 1 << UPDI_PIN;
    DDR(UPDI_PORT) |= 1 << UPDI_PIN;
    _delay_us(20);
  }

  void setUpdiTriState() {
    DDR(UPDI_PORT) &= ~(1 << UPDI_PIN);
    PORT(UPDI_PORT) &= ~(1 << UPDI_PIN);
  }

  void initiateUpdi() {
    setUpdiHigh();
    PORT(UPDI_PORT) &= ~(1 << UPDI_PIN);
    __builtin_avr_nops(5);
    setUpdiTriState();
    _delay_us(521);
  }

  void enableUpdi() {
    initiateUpdi();
    setUpdiHigh();
    UPDI::write_key(UPDI::NVM_Prog);
    setUpdiHigh();
    setUpdiTriState();
    _delay_us(521);
    setUpdiHigh();
    UPDI_io::put(UPDI::SYNCH);
    setUpdiHigh();
    setUpdiTriState();
    _delay_us(521);
  }
}
#endif

void SYS::init(void) {
  #ifdef DEBUG_ON
    DBG::initDebug();
  #endif

  #ifdef XAVR
    #ifdef __AVR_DX__
      #if (F_CPU == 24000000 | F_CPU == 20000000 | F_CPU == 16000000 | F_CPU == 12000000 | F_CPU == 8000000)
        #define FREQSEL_VAL (F_CPU/4000000L + 3)
        /* No division on clock */
        _PROTECTED_WRITE(CLKCTRL_OSCHFCTRLA, (CLKCTRL_OSCHFCTRLA & ~CLKCTRL_FREQSEL_gm ) | (FREQSEL_VAL << CLKCTRL_FREQSEL_gp ));
      #else
        #error "F_CPU defined as an unsupported value"
      #endif
    #else //0-series or 1-series
      _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB, 0);
    #endif
  #else
    #if defined(ARDUINO_AVR_LARDU_328E)
    #include <avr/power.h>
    clock_prescale_set ( (clock_div_t) __builtin_log2(32000000UL / F_CPU));
    #endif
    PORT(UPDI_PORT) = 1<<UPDI_PIN;
  #endif


  DDR(LED_PORT) |= (1 << LED_PIN);
  #ifdef LED2_PORT
  DDR(LED2_PORT) |= (1 << LED2_PIN);
  #endif
  #ifndef DISABLE_HOST_TIMEOUT
  TIMER_HOST_MAX=HOST_TIMEOUT;
  #endif
  #ifndef DISABLE_TARGET_TIMEOUT
  TIMER_TARGET_MAX=TARGET_TIMEOUT;
  #endif
  #if defined(DEBUG_ON)
  DBG::debug(0x18,0xC0,0xFF, 0xEE);
  #endif

  #ifdef EXTERNAL_HV_RECOVERY
  SYS::externalHVInit();
  #endif
}

#ifdef EXTERNAL_HV_RECOVERY
void SYS::externalHVInit(void) {
  setExternalControl(PORT(EXTERNAL_HV_PORT), DDR(EXTERNAL_HV_PORT),
                     EXTERNAL_HV_PIN, false, EXTERNAL_HV_ACTIVE_HIGH);
  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, false, EXTERNAL_DATA_ACTIVE_HIGH);
  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, false, EXTERNAL_POWER_ACTIVE_HIGH);
}

void SYS::externalHVStart(void) {
  SYS::externalHVInit();

  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, false, EXTERNAL_POWER_ACTIVE_HIGH);
  _delay_ms(115);
  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, true, EXTERNAL_POWER_ACTIVE_HIGH);
  _delay_ms(1);

  setExternalControl(PORT(EXTERNAL_HV_PORT), DDR(EXTERNAL_HV_PORT),
                     EXTERNAL_HV_PIN, true, EXTERNAL_HV_ACTIVE_HIGH);
  _delay_ms(1);
  setExternalControl(PORT(EXTERNAL_HV_PORT), DDR(EXTERNAL_HV_PORT),
                     EXTERNAL_HV_PIN, false, EXTERNAL_HV_ACTIVE_HIGH);
  _delay_ms(49);

  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, true, EXTERNAL_DATA_ACTIVE_HIGH);
  enableUpdi();
}

void SYS::externalHVDisconnect(void) {
  setExternalControl(PORT(EXTERNAL_HV_PORT), DDR(EXTERNAL_HV_PORT),
                     EXTERNAL_HV_PIN, false, EXTERNAL_HV_ACTIVE_HIGH);
  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, false, EXTERNAL_DATA_ACTIVE_HIGH);
}
#endif

void SYS::setLED(void){
  PORT(LED_PORT) |= 1 << LED_PIN;
}

void SYS::clearLED(void){
  PORT(LED_PORT) &= ~(1 << LED_PIN);
}

void SYS::setVerLED(void){
  #ifdef LED2_PORT
  PORT(LED2_PORT) |= 1 << LED2_PIN;
  #endif
}

void SYS::clearVerLED(void){
  #ifdef LED2_PORT
  PORT(LED2_PORT) &= ~(1 << LED2_PIN);
  #endif
}
