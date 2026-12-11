#pragma once
#include "Constants.h"
#include "Actuatores.h"
#include "Sensors.h"
bool templateSelect(enum Template _template);
/** Can this build apply the template? The one check every template id goes
 *  through (panel, restore, templateSelect); NO_TEMPLATE is not a template. */
bool templateAvailable(int templateId);
void prepareTofSense();
void preparePzem(String name, unsigned int tx, unsigned int rx, int hwAddress, SensorDriver driver);
int prepareNewFeature(String name, unsigned int input1, unsigned int input2, int driverCode);
#ifdef ESP32
/** Creates a DEYE_SOLARMAN feature from POST /features (name, deyeHost,
 *  deyeSerial, deyeModel, optional deyeSlaveId and delayRead). 0 on success. */
int prepareDeyeSolarman(JsonVariantConst json);
#endif
#ifdef DEYE_BLE_SUPPORT
/** Creates a DEYE_BLE feature from POST /features (name, deyeModel, optional
 *  deyeBleAddress, deyeBleName, deyeBleKeep, deyeSlaveId and delayRead). */
int prepareDeyeBle(JsonVariantConst json);
#endif
void prepareActuator(String name, unsigned int output, unsigned int input, ActuatorDriver driver, ActuatorControlType type);
int prepareVirtualSwitch(String name, unsigned int input1, unsigned int input2, ActuatorDriver driver);
void prepareCover(String name, unsigned int outputDown, unsigned int outputUp, unsigned int inputDown, unsigned int inputUp, ActuatorDriver driver, ActuatorControlType type);
void prepareGarage(String name, unsigned int gateOne, unsigned int gateTwo, unsigned int openCloseSensor, unsigned int pushSwitch, ActuatorDriver driver, ActuatorControlType type);
void prepareSHT4X(int hwAddress);
void prepareLTR303(int hwAddress);
void prepareTMF882X(int hwAddress);
void prepareHCSR04(int hwAddress, unsigned int input1, unsigned int input2);
