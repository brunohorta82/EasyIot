// The parts of esp-knx-ip the firmware names. The payload code never reaches
// the bus; tools/test_knx_bindings.py builds the real library.
#pragma once
#include "Arduino.h"
#ifndef MAX_CALLBACK_ASSIGNMENTS
#define MAX_CALLBACK_ASSIGNMENTS 10
#endif
typedef enum __knx_command_type
{
  KNX_CT_READ = 0x00, KNX_CT_ANSWER = 0x01, KNX_CT_WRITE = 0x02, KNX_CT_INDIVIDUAL_ADDR_WRITE = 0x03,
  KNX_CT_INDIVIDUAL_ADDR_REQUEST = 0x04, KNX_CT_INDIVIDUAL_ADDR_RESPONSE = 0x05, KNX_CT_ADC_READ = 0x06,
  KNX_CT_ADC_ANSWER = 0x07, KNX_CT_MEM_READ = 0x08, KNX_CT_MEM_ANSWER = 0x09, KNX_CT_MEM_WRITE = 0x0A,
  KNX_CT_MASK_VERSION_READ = 0x0C, KNX_CT_MASK_VERSION_RESPONSE = 0x0D, KNX_CT_RESTART = 0x0E,
  KNX_CT_ESCAPE = 0x0F,
} knx_command_type_t;
typedef union __address
{
  uint16_t value;
  struct { uint8_t high; uint8_t low; } bytes;
  struct __attribute__((packed)) { uint8_t line : 3; uint8_t area : 5; uint8_t member; } ga;
  struct __attribute__((packed)) { uint8_t line : 4; uint8_t area : 4; uint8_t member; } pa;
} address_t;
typedef struct __message
{
  knx_command_type_t ct;
  address_t received_on;
  uint8_t data_len;
  uint8_t *data;
} message_t;
typedef uint8_t callback_id_t;
typedef uint8_t callback_assignment_id_t;
#define CALLBACK_ASSIGNMENT_ID_MAX UINT8_MAX
typedef void (*callback_fptr_t)(message_t const &msg, void *arg);
class ESPKNXIP
{
public:
  void start() {}
  void loop() {}
  callback_id_t callback_register(String, callback_fptr_t, void * = nullptr, bool (*)() = nullptr) { return 0; }
  callback_assignment_id_t callback_assign(callback_id_t, address_t) { return 0; }
  static constexpr uint8_t callback_assignments_capacity() { return MAX_CALLBACK_ASSIGNMENTS; }
  static address_t GA_to_address(uint8_t area, uint8_t line, uint8_t member)
  {
    address_t a;
    a.ga.area = area; a.ga.line = line; a.ga.member = member;
    return a;
  }
  int8_t data_to_1byte_int(uint8_t *data) { return (int8_t)data[0]; }
  void send_1byte_int(address_t const &, knx_command_type_t, int8_t) {}
  void write_1byte_int(address_t const &, int8_t) {}
  void answer_1byte_int(address_t const &, int8_t) {}
};
extern ESPKNXIP knx;
