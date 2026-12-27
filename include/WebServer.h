#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

enum class AutoUpdateResult : uint8_t
{
  UPDATED,
  NO_UPDATE,
  FAILED
};
class AsyncWebServer;
void setupWebPanel();
/** Re-register the project's not-found handler. */
void webServerRegisterNotFound();
void initializeWebAuthCredentials();
bool startWebserver();
void stopWebserver();
void setupCaptivePortal();
/** Template ids a first setup may choose (HTML portal and setup JSON API). */
bool isCaptiveTemplateAllowed(int templateId);
/** Whether first setup asks for a template: false on an image that can build
 *  none (e.g. OnOfre AC, base and the Samsung bus listener only). */
bool setupAsksTemplate();
void stopCaptivePortal();
void setupCors();
void webserverServicesLoop();
void sendToServerEvents(String topic, String payload);
#ifdef ESP32
/** Panel events not delivered since boot (see sendToServerEvents). */
uint32_t serverEventsDropped();
/** Free bytes the features task's stack never went below (main.cpp). */
uint32_t featuresTaskStackLeft();
#endif
AutoUpdateResult performUpdate();
bool storeOtaFailureForRestart();
#ifndef ESP8266
/** Journals "interrupted" before an update; the outcome replaces it. */
bool journalOtaInterruption();
/** Removes the journal once the update was written. */
void clearOtaFailureJournal();
#endif
void restoreOtaFailureStatus();

/* Progress of an over-the-air update, so the panel can show a bar and, when it
   fails, the reason. Every target journals a failure across the controlled
   recovery reboot that follows it. */
enum class OtaState
{
  IDLE,
  RUNNING,
  FAILED,
  DONE
};
struct OtaStatus
{
  OtaState state{OtaState::IDLE};
  int percent{0};
  char error[64]{};
};
extern OtaStatus otaStatus;
void otaStatusJson(JsonVariant &root);
