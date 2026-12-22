#pragma once
#include "Features.h"
#include "Constants.h"
#include "Actuatores.h"
#include "Sensors.h"
bool templateSelect(enum Template _template);
/** Can this build apply the template? The one check every template id goes
 *  through (panel, restore, templateSelect); NO_TEMPLATE is not a template. */
bool templateAvailable(int templateId);
void prepareTofSense();
void prepareTofSense(String name, unsigned int rx, unsigned int tx);
void prepareSen0676(String name, unsigned int rx, unsigned int tx);
void preparePzem(String name, unsigned int tx, unsigned int rx, int hwAddress, SensorDriver driver);
/** Creates a feature from POST /features. An actuator with no output is
 *  virtual; with output1 (and output2 for a cover: down, up) it drives relays
 *  and needs a restart to start (see prepareNewActuator). 0 on success, else a
 *  result code the panel maps in featureError(). */
int prepareNewFeature(String name, unsigned int input1, unsigned int input2, int driverCode,
                      unsigned int output1 = DefaultPins::noGPIO,
                      unsigned int output2 = DefaultPins::noGPIO);
#ifdef WITH_DEYE_SOLARMAN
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
int prepareNewActuator(String name, unsigned int input1, unsigned int input2,
                       unsigned int output1, unsigned int output2, ActuatorDriver driver);
void prepareCover(String name, unsigned int outputDown, unsigned int outputUp, unsigned int inputDown, unsigned int inputUp, ActuatorDriver driver, ActuatorControlType type);
void prepareGarage(String name, unsigned int gateOne, unsigned int gateTwo, unsigned int openCloseSensor, unsigned int pushSwitch, ActuatorDriver driver, ActuatorControlType type);
void prepareSHT4X(int hwAddress);
void prepareLTR303(int hwAddress);
void prepareTMF882X(int hwAddress);
void prepareHCSR04(int hwAddress, unsigned int input1, unsigned int input2);
