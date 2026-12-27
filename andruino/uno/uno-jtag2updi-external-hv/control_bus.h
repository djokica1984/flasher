#ifndef ANDRUINO_CONTROL_BUS_H
#define ANDRUINO_CONTROL_BUS_H

#include <stdint.h>

namespace ControlBus {
void init();
void handleHostCommand();
void setRecoveryDescriptorStage(uint8_t stage);
uint8_t recoveryDescriptorStage();
void setRecoveryDescriptorCrc(uint16_t calculated, uint16_t received);
void persistRecoveryDescriptorCommand(uint8_t command, bool dispatch);
void persistRecoveryDescriptorDiagnostics();
void persistRecoveryDescriptorStage();
}

#endif
