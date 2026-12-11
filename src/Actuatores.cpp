#include "Features.h"
#include "Actuatores.h"
#include "Irrigation.h"
#include "HomeAssistantMqttDiscovery.h"
#include "WebServer.h"
#include "Constants.h"
#include "ConfigOnofre.h"
#include "Mqtt.h"
#include "CoreWiFi.h"
#ifdef WITH_KNX
#include <esp-knx-ip.h>
#include "KnxBindings.h"
#include "DeviceLog.h"
// platformio.ini sizes the library's table (-D MAX_CALLBACK_ASSIGNMENTS) for
// knxbind::kMaxFeatures features: the two numbers must not drift apart.
static_assert(MAX_CALLBACK_ASSIGNMENTS >= knxbind::kAssignments,
              "MAX_CALLBACK_ASSIGNMENTS in platformio.ini is smaller than knxbind::kAssignments");
#endif
#include "LedStrip.h"
#include "CloudIO.h"
#include "LittleFS.h"
#include <time.h>
extern ConfigOnofre config;

namespace
{
void controlFromGpio(const char *featureId, int state)
{
  const ConfigUpdateResult result =
      config.controlFeature(StateOrigin::GPIO_INPUT, featureId, state);
  if (result == ConfigUpdateResult::PERSISTENCE_FAILED)
    config.reportControlPersistenceFailure(StateOrigin::GPIO_INPUT, featureId);
}
}

void shuttersOperationHandler(Shutters *s, ShuttersOperation operation)
{
  switch (operation)
  {
  case ShuttersOperation::UP:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Operation:      %s" CR, tags::actuatores, "UP");
#endif
#ifdef ESP32
    writeToPIN(s->downPin, LOW);
    delay(1);
    writeToPIN(s->upPin, HIGH);
#else
    writeToPIN(s->downPin, HIGH);
    delay(1);
    writeToPIN(s->upPin, HIGH);
#endif
    break;
  case ShuttersOperation::DOWN:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Operation:      %s" CR, tags::actuatores, "DOWN");
#endif
    writeToPIN(s->downPin, HIGH);
    delay(1);
    writeToPIN(s->upPin, LOW);
    break;
  case ShuttersOperation::HALT:
#ifdef DEBUG_ONOFRE
    Log.notice("%s Operation:      %s" CR, tags::actuatores, "STOP");
#endif
#ifdef ESP32
    writeToPIN(s->downPin, LOW);
    delay(1);
    writeToPIN(s->upPin, LOW);
#else
    writeToPIN(s->downPin, LOW);
#endif
    break;
  }
#ifdef DEBUG_ONOFRE
  Log.notice("%s upPin:          %d" CR, tags::actuatores, s->upPin);
  Log.notice("%s downPin :       %d" CR, tags::actuatores, s->downPin);
#endif
}

void onShuttersLevelReached(Shutters *shutters, uint8_t level)
{
  for (auto &a : config.actuatores)
  {
    if (a.ready && a.id == shutters->actuatorId)
    {
      a.state = level;
      a.notifyState(StateOrigin::INTERNAL);
    }
  }
}
#ifdef WITH_KNX
bool knxBindFeature(const char *name, uint8_t area, uint8_t line, uint8_t member)
{
  const uint8_t failed = knxbind::bind(area, line, member, [](const knxbind::GroupAddress &ga)
                                       { return knx.callback_assign(config.knxIdRegister, knx.GA_to_address(ga.area, ga.line, ga.member)) != CALLBACK_ASSIGNMENT_ID_MAX; });
  if (failed == 0)
    return true;
  // Once per feature and boot: the bindings are only made when a feature is set up.
  deviceLog("knx: %s (%u/%u/%u) sem lugar para %u endereco(s), limite %u",
            name, area, line, member, failed, (unsigned)knx.callback_assignments_capacity());
  return false;
}

void actuatoresCallback(message_t const &msg, void *arg)
{
#ifdef DEBUG_ONOFRE
  Log.notice("%s KNX PA %d.%d.%d" CR, tags::actuatores, msg.received_on.pa.area, msg.received_on.pa.line, msg.received_on.pa.member);
  Log.notice("%s KNX GA %d.%d.%d" CR, tags::actuatores, msg.received_on.ga.area, msg.received_on.ga.line, msg.received_on.ga.member);
#endif

#ifdef LED_STRIP
  {
    // the LED strip answers KNX too: on and off, with state reported back
    const uint8_t a = msg.received_on.ga.area, l = msg.received_on.ga.line, m = msg.received_on.ga.member;
    if (msg.ct == KNX_CT_WRITE || msg.ct == KNX_CT_ANSWER)
      ledStripKnxWrite(a, l, m, knx.data_to_1byte_int(msg.data));
    else if (msg.ct == KNX_CT_READ)
    {
      int ledState;
      if (ledStripKnxRead(a, l, m, ledState))
        knx.answer_1byte_int(msg.received_on, ledState);
    }
  }
#endif

  for (auto &s : config.actuatores)
  {
    if (!s.ready || !s.isKnxSupport())
    {
      continue;
    }
    if (s.knxAddress[0] == msg.received_on.ga.area && (s.knxAddress[1] == msg.received_on.ga.line || (msg.received_on.ga.line == 0 && msg.received_on.ga.member == 0)) && (s.knxAddress[2] == msg.received_on.ga.member || msg.received_on.ga.member == 0))
    {
      switch (msg.ct)
      {
      case KNX_CT_ADC_ANSWER:
      case KNX_CT_ADC_READ:
      case KNX_CT_ESCAPE:
      case KNX_CT_INDIVIDUAL_ADDR_REQUEST:
      case KNX_CT_INDIVIDUAL_ADDR_RESPONSE:
      case KNX_CT_INDIVIDUAL_ADDR_WRITE:
      case KNX_CT_MASK_VERSION_READ:
      case KNX_CT_MASK_VERSION_RESPONSE:
      case KNX_CT_MEM_ANSWER:
      case KNX_CT_MEM_READ:
      case KNX_CT_MEM_WRITE:
      case KNX_CT_READ:
        if (s.knxAddress[0] == msg.received_on.ga.area && s.knxAddress[1] == msg.received_on.ga.line && s.knxAddress[2] == msg.received_on.ga.member)
        {
          knx.answer_1byte_int(msg.received_on, s.state);
        }
        break;
      case KNX_CT_RESTART:
        break;
      case KNX_CT_ANSWER:
      case KNX_CT_WRITE:
      {
#ifdef DEBUG_ONOFRE
        Log.notice("%s KNX %s" CR, tags::actuatores, KNX_CT_ANSWER == msg.ct ? "SYNC" : "WRITE");
#endif
        int state = knx.data_to_1byte_int(msg.data);
        if (s.state != state)
        {
          s.changeState(StateOrigin::KNX, state);
          if (!config.persist())
            config.reportControlPersistenceFailure(StateOrigin::KNX, s.uniqueId);
        }
        break;
      }
      };
    }
  }
}
#endif
void toogle(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::TOGGLE);
    }
  }
}
void openShutter(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::OFF_OPEN);
    }
  }
}
void openShutterLatch(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::OFF_OPEN);
    }
  }
}
void stopShutterLatch(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      if ((digitalRead(a.inputs[0]) && digitalRead(a.inputs[1])))
      {
        controlFromGpio(a.uniqueId, ActuatorState::STOP);
      }
    }
  }
}
void closeShutterLatch(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::ON_CLOSE);
    }
  }
}
void closeShutter(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::ON_CLOSE);
    }
  }
}
void rotateShutter(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::ON_CLOSE);
    }
  }
}
void stopShutter(Button2 &btn)
{
  for (auto a : config.actuatores)
  {
    if (a.id == btn.getID())
    {
      controlFromGpio(a.uniqueId, ActuatorState::STOP);
    }
  }
}
void garageNotify(Button2 &btn)
{
  for (auto &a : config.actuatores)
  {
    if (a.ready && a.id == btn.getID())
    {

      a.state = a.garageStateFromSensor(digitalRead(btn.getPin()));
      a.notifyState(StateOrigin::GPIO_INPUT);
    }
  }
}

void Actuator::rebuildInputHandlers()
{
  buttons.clear();
  if (isLight() || isSwitch() || isGardenValve())
  {
    for (auto input : inputs)
    {
      Button2 button;
      button.begin(input);
      button.setID(id);
      switch (driver)
      {
      case ActuatorDriver::LIGHT_PUSH:
      case ActuatorDriver::SWITCH_PUSH:
      case ActuatorDriver::GARDEN_VALVE:
        button.setPressedHandler(toogle);
        break;
      case ActuatorDriver::LIGHT_LATCH:
      case ActuatorDriver::SWITCH_LATCH:
        button.setChangedHandler(toogle);
        break;
      default:
        continue;
      }
      button.loop();
      buttons.push_back(button);
    }
  }
  else if (isGarage() && typeControl == ActuatorControlType::GPIO_OUTPUT && !inputs.empty())
  {
    Button2 button;
    button.begin(inputs[0]);
    button.setID(id);
    button.setDebounceTime(1000);
    button.setChangedHandler(garageNotify);
    button.loop();
    buttons.push_back(button);
    state = garageStateFromSensor(digitalRead(inputs[0]));
  }
  else if (isCover())
  {
    if ((ActuatorDriver::COVER_DUAL_PUSH == driver || ActuatorDriver::COVER_DUAL_LATCH == driver) && inputs.size() == 2)
    {
      Button2 buttonOpen;
      buttonOpen.begin(inputs[0]);
      buttonOpen.setID(id);
      Button2 buttonClose;
      buttonClose.begin(inputs[1]);
      buttonClose.setID(id);
      if (ActuatorDriver::COVER_DUAL_PUSH == driver)
      {
        buttonOpen.setPressedHandler(openShutter);
        buttonOpen.setLongClickTime(500);
        buttonOpen.setLongClickDetectedHandler(stopShutter);
        buttonOpen.setDoubleClickHandler(stopShutter);
        buttonClose.setLongClickTime(500);
        buttonClose.setLongClickDetectedHandler(stopShutter);
        buttonClose.setDoubleClickHandler(stopShutter);
        buttonClose.setPressedHandler(closeShutter);
      }
      else if (ActuatorDriver::COVER_DUAL_LATCH == driver)
      {
        buttonOpen.setChangedHandler(stopShutterLatch);
        buttonOpen.setPressedHandler(openShutter);
        buttonClose.setChangedHandler(stopShutterLatch);
        buttonClose.setPressedHandler(closeShutter);
      }
      buttonOpen.loop();
      buttonClose.loop();
      buttons.push_back(buttonOpen);
      buttons.push_back(buttonClose);
    }
    else if (ActuatorDriver::COVER_SINGLE_PUSH == driver && inputs.size() > 0)
    {
      Button2 buttonRotate;
      buttonRotate.begin(inputs[0]);
      buttonRotate.setDebounceTime(50);
      buttonRotate.setID(id);
      buttonRotate.setLongClickTime(500);
      buttonRotate.setLongClickDetectedHandler(stopShutter);
      buttonRotate.setClickHandler(toogle);
      buttonRotate.setDoubleClickHandler(stopShutter);
      buttonRotate.loop();
      buttons.push_back(buttonRotate);
    }
  }
}

void Actuator::setup()
{
  ready = false;
  id = config.featureIds++;
  // Irrigation valve state is runtime-only. A reset, power loss, or unrelated
  // configuration save must never reopen a valve from a persisted ON value.
  if (isGardenValve())
    state = ActuatorState::OFF_OPEN;
  if (isCover() && outputs.size() == 2 && typeControl == ActuatorControlType::GPIO_OUTPUT)
  {
    shutter = new Shutters(outputs[0], outputs[1], id);
    shutter->setOperationHandler(shuttersOperationHandler)
        .restoreState(state, upCourseTime * 1000, downCourseTime * 1000)
        .setCourseTime(upCourseTime * 1000, downCourseTime * 1000)
        .onLevelReached(onShuttersLevelReached)
        .begin();
  }
  for (auto output : outputs)
  {
    configPIN(output, OUTPUT);
    writeToPIN(output, 0);
    if (isLight() || isSwitch() || isGardenValve())
    {
      writeToPIN(output, state);
    }
  }

  rebuildInputHandlers();

#ifdef WITH_KNX
  if (isKnxSupport())
    knxUnbound = !knxBindFeature(name, knxAddress[0], knxAddress[1], knxAddress[2]);
#endif
  ready = true;
}

void Actuator::deactivateForConfigUpdate()
{
  if (!ready)
    return;

  // A normal stop is completed by a later Shutters::loop() call. Configuration
  // updates stop looping an inert actuator, so reset is required here: it sends
  // HALT to the relays synchronously before their GPIO ownership changes.
  ready = false;
  if (isCover() && typeControl == ActuatorControlType::GPIO_OUTPUT && shutter != nullptr)
    shutter->reset();
}

FeatureTopic Actuator::readTopic()
{
  return FeatureTopic("onofre", config.chipId, familyToText().c_str(), uniqueId, "state");
}
FeatureTopic Actuator::writeTopic()
{
  return FeatureTopic("onofre", config.chipId, familyToText().c_str(), uniqueId, "set");
}
FeatureTopic Actuator::cloudIOreadTopic()
{
  return FeatureTopic(config.cloudIOUsername, config.chipId, familyToText().c_str(), uniqueId, "status");
}
FeatureTopic Actuator::cloudIOwriteTopic()
{
  return FeatureTopic(config.cloudIOUsername, config.chipId, familyToText().c_str(), uniqueId, "set");
}

void Actuator::notifyState(StateOrigin origin)
{
  if (state <= 100)
  {
    String stateStr = String(state);
    // Notify by MQTT/Homeassistant
    if (isRelay() && mqttConnected())
    {
      publishOnMqtt(readTopic(), stateStr.c_str(), true);
    }

    // Notify by MQTT OnofreCloud
    if (isRelay() && cloudIOConnected())
    {
      notifyStateToCloudIO(cloudIOreadTopic(), stateStr.c_str());
      // A valve moving is the only thing that changes the irrigation picture
      // often, and the apps draw a countdown from it.
      if (isGardenValve())
        notifyIrrigation();
    }

    // Notify by SSW Webpanel
    sendToServerEvents(uniqueId, stateStr.c_str());
  }
#ifdef WITH_KNX
  // Notify by KNX
  if (StateOrigin::INTERNAL != origin && StateOrigin::KNX != origin && isKnxSupport())
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s KNX State:     %d" CR, tags::actuatores, state);
#endif
    knx.write_1byte_int(knx.GA_to_address(knxAddress[0], knxAddress[1], knxAddress[2]), state);
  }
#endif
}

bool Actuator::valveClock(unsigned long &left, unsigned long &total) const
{
  if (driver != ActuatorDriver::GARDEN_VALVE || state != ActuatorState::ON_CLOSE)
    return false;
  if (irrigation.zoneCountdown(uniqueId, left, total))
    return true;
  if (autoOff == 0ul)
    return false;
  const unsigned long elapsed = (millis() - lastChange) / 1000ul;
  total = autoOff;
  left = elapsed < total ? total - elapsed : 0ul;
  return true;
}

Actuator *Actuator::changeState(StateOrigin origin, int state)
{
  if (!ready)
    return this;

  lastChange = millis();
  if (!isGarage() && this->state == state)
    return this;
  // How many irrigation zones may be open at once is what the supply pressure
  // feeds, so it is configured per installation (1-5) rather than fixed here.
  // The guard belongs in this function, not in an interface: a wall button, MQTT,
  // the cloud and the web panel all reach a valve through it, so anywhere else it
  // would be advisory. Closing the excess recurses once with OFF_OPEN, which
  // cannot re-enter this branch.
  if (isGardenValve() && state == ActuatorState::ON_CLOSE)
  {
    std::vector<Actuator *> open;
    for (auto &other : config.actuatores)
    {
      if (other.isGardenValve() && strcmp(other.uniqueId, uniqueId) != 0 &&
          other.state == ActuatorState::ON_CLOSE)
        open.push_back(&other);
    }
    // Oldest first, counting this valve against the limit since it is about to
    // open: the zone that has been watering longest is the one with least left
    // to lose, and it is the least likely to be what someone just asked for.
    while (open.size() + 1 > irrigation.openZoneLimit())
    {
      auto oldest = open.begin();
      for (auto it = open.begin(); it != open.end(); ++it)
      {
        if ((long)((*it)->lastChange - (*oldest)->lastChange) < 0)
          oldest = it;
      }
#ifdef DEBUG_ONOFRE
      Log.notice("%s Closing %s: %d zone(s) at a time." CR, tags::actuatores,
                 (*oldest)->name, irrigation.openZoneLimit());
#endif
      (*oldest)->changeState(StateOrigin::INTERNAL, ActuatorState::OFF_OPEN);
      open.erase(oldest);
    }
  }
#ifdef DEBUG_ONOFRE
  Log.notice("%s Name:      %s" CR, tags::actuatores, name);
  Log.notice("%s State:     %d" CR, tags::actuatores, state);
  Log.notice("%s From : %d" CR, tags::actuatores, origin);
  Log.notice("%s Family : %d" CR, tags::actuatores, driver);
#endif
  if (typeControl == ActuatorControlType::GPIO_OUTPUT && outputs.size() > 0)
  {
    if (isCover())
    {
      // A malformed legacy cover can reach runtime without a Shutters
      // instance. Fail closed instead of dereferencing a null pointer.
      if (shutter == nullptr)
        return this;

      int level = state;
      if (level == ActuatorState::STOP)
        shutter->stop();
      else
        shutter->setLevel(max(0, min(100, level)));
    }
    else if (isGarage())
    {
      writeToPIN(outputs[0], HIGH);
      delay(1000);
      writeToPIN(outputs[0], LOW);
    }
    else if ((isLight() || isSwitch() || isGardenValve()))
    {
      if (state == ActuatorState::ON_CLOSE || state == ActuatorState::OFF_OPEN)
        writeToPIN(outputs[0], state ? HIGH : LOW);
      else
        return this;
    }
  }
  else if (typeControl == ActuatorControlType::VIRTUAL)
  {
#ifdef DEBUG_ONOFRE
    Log.notice("%s Virtual Switch triggered: %s" CR, tags::actuatores, name);
#endif
    for (auto &sw : config.actuatores)
    {
      if (sw.ready && isKnxSupport() && sw.isKnxSupport() && strcmp(sw.uniqueId, uniqueId) != 0)
      {
        if (sw.isRelay() && sw.knxAddress[0] == knxAddress[0] && ((knxAddress[1] == 0 && knxAddress[2] == 0) || (knxAddress[1] == sw.knxAddress[1] && knxAddress[2] == 0)))
        {
          sw.changeState(StateOrigin::INTERNAL, state);
        }
      }
    }
  }
  else
  {
    return this;
  }
  this->state = state;
  this->notifyState(origin);
  if (isKnxGroup())
  {
    for (auto &sw : config.actuatores)
    {
      if (sw.ready && sw.isKnxSupport() && strcmp(sw.uniqueId, uniqueId) != 0)
      {
        if (sw.knxAddress[0] == knxAddress[0] && ((knxAddress[1] == 0 && knxAddress[2] == 0) || (knxAddress[1] == sw.knxAddress[1] && knxAddress[2] == 0)))
        {
#ifdef DEBUG_ONOFRE
          Log.notice("%s KNX Group: %s" CR, tags::actuatores, sw.name);
#endif
          sw.state = state;
          sw.notifyState(StateOrigin::INTERNAL);
        }
      }
    }
  }
  return this;
}
