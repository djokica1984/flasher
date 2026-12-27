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
#ifdef EXTERNAL_UPDI_A7_SENSE
#include <Arduino.h>
#endif

#ifdef EXTERNAL_HV_RECOVERY
namespace {
  bool externalHVArmed = false;
#ifdef EXTERNAL_POWER_ON_DEFAULT
  HvPowerPolicy externalHVPowerPolicy;
#else
  bool externalHVFinishPending = false;
#endif
  bool externalHVOutputActive = false;
#ifdef EXTERNAL_HV_CHIP_ERASE
  bool externalHVEraseRequested = false;
  HvChipErase::Result externalHVEraseResult = HvChipErase::KeyNoResponse;
#ifdef EXTERNAL_HV_FORCE_ERASE
  bool externalHVForceEraseRequested = false;
#endif

  struct ErasePort {
    void sendEraseKey() { UPDI::write_key(UPDI::Chip_Erase); }
    void disableContentionDetection() { UPDI::stcs(UPDI::Control_B, 0x08); }
    void sendProgrammingKey() { UPDI::write_key(UPDI::NVM_Prog); }
    void pause() { _delay_us(20); }
    void assertReset() { UPDI::stcs(UPDI::ASI_Reset_Request, 0x59); }
    void releaseReset() { UPDI::stcs(UPDI::ASI_Reset_Request, 0x00); }
    void waitRetry() { _delay_ms(20); }
    bool readKeyStatus(uint8_t &value) { return read(UPDI::ASI_Key_Status, value); }
    bool readSystemStatus(uint8_t &value) { return read(UPDI::ASI_System_Status, value); }
    bool read(UPDI::reg reg, uint8_t &value) {
      SYS::clearTimeouts();
      value = UPDI::ldcs(reg);
      const bool responded = !(SYS::checkTimeouts() & WAIT_FOR_TARGET);
      SYS::clearTimeouts();
      return responded;
    }
  };
#endif
#ifdef EXTERNAL_HV_FORCE_ERASE
  constexpr uint8_t TARGET_POWER_SETTLE_MS = 2;
#elif defined(EXTERNAL_HV_DLLOYDEV_TIMING)
  constexpr uint8_t TARGET_POWER_SETTLE_MS = 1;
#else
  constexpr uint8_t TARGET_POWER_SETTLE_MS = 65;
#endif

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

  void setExternalHVOutput(bool active) {
    if (externalHVOutputActive == active) return;
    setExternalControl(PORT(EXTERNAL_HV_PORT), DDR(EXTERNAL_HV_PORT),
                       EXTERNAL_HV_PIN, active, EXTERNAL_HV_ACTIVE_HIGH);
    externalHVOutputActive = active;
  }

  void cycleTargetPower() {
    setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                       EXTERNAL_POWER_PIN, false, EXTERNAL_POWER_ACTIVE_HIGH);
    _delay_ms(115);
    setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                       EXTERNAL_POWER_PIN, true, EXTERNAL_POWER_ACTIVE_HIGH);
    _delay_us(10);
  }

  void externalUpdiHigh() {
    const uint8_t mask = 1 << UPDI_PIN;
    PORT(UPDI_PORT) |= mask;
    DDR(UPDI_PORT) |= mask;
    _delay_us(20);
  }

  void externalUpdiTriState() {
    const uint8_t mask = 1 << UPDI_PIN;
    DDR(UPDI_PORT) &= ~mask;
    PORT(UPDI_PORT) &= ~mask;
  }

  void externalUpdiIdle() {
    externalUpdiHigh();
    externalUpdiTriState();
    _delay_us(521);
    externalUpdiHigh();
  }

  void externalUpdiEnable() {
    const uint8_t mask = 1 << UPDI_PIN;
#ifdef EXTERNAL_HV_DATASHEET_TIMING
    PORT(UPDI_PORT) &= ~mask;
    DDR(UPDI_PORT) |= mask;
#else
    externalUpdiHigh();
    PORT(UPDI_PORT) &= ~mask;
#endif
    // Match the sub-microsecond UPDI-enable low pulse used by dlloydev.
    __builtin_avr_nops(5);
    externalUpdiTriState();
    // Keep the line high-impedance for the datasheet's pre-SYNC interval.
    _delay_us(521);

    externalUpdiHigh();
#ifdef EXTERNAL_HV_CHIP_ERASE
    if (externalHVEraseRequested) {
      externalHVEraseRequested = false;
      ErasePort port;
#ifdef EXTERNAL_HV_FORCE_ERASE
      externalHVEraseResult = externalHVForceEraseRequested
          ? HvChipErase::runWithoutKeyStatus(port) : HvChipErase::run(port);
      externalHVForceEraseRequested = false;
#else
      externalHVEraseResult = HvChipErase::run(port);
#endif
      externalUpdiTriState();
      return;
    }
#endif
    UPDI::write_key(UPDI::NVM_Prog);
    externalUpdiIdle();
    UPDI_io::put(UPDI::SYNCH);
    externalUpdiHigh();
    externalUpdiTriState();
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
  #ifdef EXTERNAL_POWER_ON_DEFAULT
  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, true, EXTERNAL_POWER_ACTIVE_HIGH);
  #endif
  #endif
}

#ifdef EXTERNAL_HV_RECOVERY
void SYS::externalHVInit(void) {
  externalHVArmed = false;
#ifndef EXTERNAL_POWER_ON_DEFAULT
  externalHVFinishPending = false;
#endif
  setExternalControl(PORT(EXTERNAL_HV_PORT), DDR(EXTERNAL_HV_PORT),
                     EXTERNAL_HV_PIN, false, EXTERNAL_HV_ACTIVE_HIGH);
  externalHVOutputActive = false;
  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, false, EXTERNAL_DATA_ACTIVE_HIGH);
#ifndef EXTERNAL_POWER_ON_DEFAULT
  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, false, EXTERNAL_POWER_ACTIVE_HIGH);
#endif
}

void SYS::externalHVArm(void) {
  setExternalHVOutput(false);
  externalHVArmed = true;
}

void SYS::externalHVDisarm(void) {
  externalHVArmed = false;
  setExternalHVOutput(false);
}

void SYS::externalHVEnterManual(void) {
  externalHVArmed = false;
#ifdef EXTERNAL_POWER_ON_DEFAULT
  externalHVPowerPolicy.clear();
#else
  externalHVFinishPending = false;
#endif
}

void SYS::externalHVManualOutput(bool enabled) {
  setExternalHVOutput(enabled);
}

bool SYS::externalHVIsArmed(void) {
  return externalHVArmed;
}

#ifdef EXTERNAL_UPDI_A7_SENSE
bool SYS::externalHVA7Pulse(uint16_t &powerOff, uint16_t &beforeHv,
                            uint16_t &duringHv, uint16_t &afterHv
                            #ifdef EXTERNAL_UPDI_A7_RELEASE
                            , uint16_t &afterRelease
                            #endif
                            ) {
  const uint8_t savedSreg = SREG;
  cli();
  SYS::externalHVEnterManual();
  SYS::externalHVInit();
  externalUpdiTriState();
  if (!(ADCSRA & _BV(ADEN))) {
    SREG = savedSreg;
    return false;
  }
  analogRead(A7);
  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, false, EXTERNAL_POWER_ACTIVE_HIGH);
  _delay_ms(115);
  analogRead(A7);
  powerOff = analogRead(A7);
  setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                     EXTERNAL_POWER_PIN, true, EXTERNAL_POWER_ACTIVE_HIGH);
  _delay_us(1800);
  analogRead(A7);
  beforeHv = analogRead(A7);
  setExternalHVOutput(true);
  _delay_us(80);
  // Start one conversion during the pulse; turn HV off before reading it.
  ADCSRA |= _BV(ADSC);
  _delay_us(120);
  setExternalHVOutput(false);
  if (ADCSRA & _BV(ADSC)) {
    SREG = savedSreg;
    return false;
  }
  duringHv = ADC;
  #ifdef EXTERNAL_UPDI_A7_RELEASE
  // The next conversion samples the isolated node shortly after HV release.
  ADCSRA |= _BV(ADSC);
  _delay_us(120);
  if (ADCSRA & _BV(ADSC)) {
    SREG = savedSreg;
    return false;
  }
  afterRelease = ADC;
  _delay_us(80);
  #else
  _delay_us(200);
  #endif
  afterHv = analogRead(A7);
  SREG = savedSreg;
  return true;
}
#endif

void SYS::externalHVStart(bool powerCycle) {
  if (!externalHVArmed) {
    SYS::externalHVDisarm();
    return;
  }
  externalHVArmed = false;
  SYS::externalHVInit();

  if (powerCycle) {
    cycleTargetPower();
  } else {
    setExternalControl(PORT(EXTERNAL_POWER_PORT), DDR(EXTERNAL_POWER_PORT),
                       EXTERNAL_POWER_PIN, true, EXTERNAL_POWER_ACTIVE_HIGH);
    _delay_us(10);
  }
#ifdef EXTERNAL_HV_DLLOYDEV_TIMING
  externalUpdiTriState();
#endif
  _delay_ms(TARGET_POWER_SETTLE_MS);

#ifdef EXTERNAL_HV_DATASHEET_TIMING
  const uint8_t savedSreg = SREG;
  cli();
#endif
  setExternalHVOutput(true);
#ifdef EXTERNAL_HV_FORCE_ERASE
  _delay_us(200);
#else
  _delay_us(700);
#endif
  setExternalHVOutput(false);

#ifdef EXTERNAL_HV_FORCE_ERASE
  _delay_us(10);
#elif defined(EXTERNAL_HV_DLLOYDEV_TIMING)
  _delay_ms(49);
#else
  externalUpdiTriState();
  _delay_us(5);
#endif
  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, true, EXTERNAL_DATA_ACTIVE_HIGH);
  externalUpdiEnable();
#ifdef EXTERNAL_HV_DATASHEET_TIMING
  SREG = savedSreg;
#endif
#ifdef EXTERNAL_POWER_ON_DEFAULT
  externalHVPowerPolicy.recoveryStarted();
#else
  externalHVFinishPending = true;
#endif
}

void SYS::externalHVDisconnect(void) {
  SYS::externalHVDisarm();
  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, false, EXTERNAL_DATA_ACTIVE_HIGH);
}

void SYS::externalHVFinish(void) {
#ifdef EXTERNAL_POWER_ON_DEFAULT
  if (!externalHVPowerPolicy.pending()) return;
  const bool needsPowerCycle = externalHVPowerPolicy.finish();
#else
  if (!externalHVFinishPending) return;
  externalHVFinishPending = false;
#endif
  SYS::externalHVDisarm();
  setExternalControl(PORT(EXTERNAL_DATA_PORT), DDR(EXTERNAL_DATA_PORT),
                     EXTERNAL_DATA_PIN, false, EXTERNAL_DATA_ACTIVE_HIGH);
#ifdef EXTERNAL_POWER_ON_DEFAULT
  if (needsPowerCycle) cycleTargetPower();
#else
  cycleTargetPower();
#endif
}

#ifdef EXTERNAL_POWER_ON_DEFAULT
void SYS::externalHVMarkFuseWrite(void) {
  externalHVPowerPolicy.fuseWritten();
}
#endif

#ifdef EXTERNAL_HV_CHIP_ERASE
HvChipErase::Result SYS::externalHVErase(void) {
  const uint8_t savedSreg = SREG;
  cli();
  externalHVEraseRequested = true;
  externalHVEraseResult = HvChipErase::KeyNoResponse;
  SYS::externalHVArm();
  SYS::externalHVStart(true);
  SREG = savedSreg;
  return externalHVEraseResult;
}

#ifdef EXTERNAL_HV_FORCE_ERASE
HvChipErase::Result SYS::externalHVForceErase(void) {
  externalHVForceEraseRequested = true;
  return SYS::externalHVErase();
}
#endif
#endif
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
