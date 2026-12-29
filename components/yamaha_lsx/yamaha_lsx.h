#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#ifdef USE_LIGHT
#include "esphome/components/light/light_output.h"
#include "esphome/components/light/light_state.h"
#endif

#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif

#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif

#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_spp_api.h"

#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

namespace esphome {
namespace yamaha_lsx {

class YamahaLSXHub;

#ifdef USE_LIGHT
class YamahaLSXLight : public light::LightOutput {
 public:
  void set_parent(YamahaLSXHub *parent) { this->parent_ = parent; }
  light::LightTraits get_traits() override;
  void setup_state(light::LightState *state) override { this->light_state_ = state; }
  void write_state(light::LightState *state) override;
  light::LightState *get_light_state() const { return this->light_state_; }
  void reset_tx_dedup() { this->has_last_tx_ = false; }

 protected:
  YamahaLSXHub *parent_{nullptr};
  light::LightState *light_state_{nullptr};
  bool has_last_tx_{false};
  bool last_tx_on_{false};
  uint8_t last_tx_level_{1};
  uint32_t last_tx_ms_{0};
};
#endif

#ifdef USE_SWITCH
class YamahaLSXPowerSwitch : public switch_::Switch {
 public:
  void set_parent(YamahaLSXHub *parent) { this->parent_ = parent; }

 protected:
  void write_state(bool state) override;
  YamahaLSXHub *parent_{nullptr};
};

class YamahaLSXConnectionSwitch : public switch_::Switch {
 public:
  void set_parent(YamahaLSXHub *parent) { this->parent_ = parent; }
  bool get_initial_enabled_state() { return this->get_initial_state_with_restore_mode().value_or(true); }

 protected:
  void write_state(bool state) override;
  YamahaLSXHub *parent_{nullptr};
};
#endif

#ifdef USE_NUMBER
class YamahaLSXVolumeNumber : public number::Number {
 public:
  void set_parent(YamahaLSXHub *parent) { this->parent_ = parent; }

 protected:
  void control(float value) override;
  YamahaLSXHub *parent_{nullptr};
};
#endif

class YamahaLSXHub : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void set_mac_address(const std::array<uint8_t, 6> &mac);
  void set_spp_channel(uint8_t channel) { this->spp_channel_ = channel; }
  void set_keep_bt_alive(bool keep) { this->keep_bt_alive_ = keep; }

#ifdef USE_LIGHT
  void set_light_output(YamahaLSXLight *light_output) { this->light_output_ = light_output; }
#endif
#ifdef USE_SWITCH
  void set_power_switch(YamahaLSXPowerSwitch *sw) { this->power_switch_ = sw; }
  void set_bt_connection_switch(YamahaLSXConnectionSwitch *sw) { this->bt_connection_switch_ = sw; }
#endif
#ifdef USE_NUMBER
  void set_volume_number(YamahaLSXVolumeNumber *num) { this->volume_number_ = num; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_connected_binary_sensor(binary_sensor::BinarySensor *bs) { this->connected_binary_sensor_ = bs; }
  void set_charging_binary_sensor(binary_sensor::BinarySensor *bs) { this->charging_binary_sensor_ = bs; }
#endif
#ifdef USE_SENSOR
  void set_battery_level_sensor(sensor::Sensor *s) { this->battery_level_sensor_ = s; }
#endif
#ifdef USE_TIME
  void set_time(time::RealTimeClock *time_comp) { this->time_ = time_comp; }
#endif

  // Public control and status helpers
  bool is_connected() const { return this->connected_; }
  bool is_bt_enabled() const { return this->bt_enabled_; }
  bool is_updating_light_from_device() const { return this->updating_light_from_device_; }
  uint8_t get_light_min() const { return this->light_min_; }
  uint8_t get_light_max() const { return this->light_max_; }
  uint8_t get_volume_max() const { return this->volume_max_; }

  void connect();
  void disconnect();
  void set_bt_enabled(bool enabled);
  void send_light_command(bool is_on, uint8_t level);
  bool send_audio_power(bool on);
  void send_volume(uint8_t volume);
  void sync_clock();
  void request_resync();
  void send_raw_payload(const std::vector<uint8_t> &payload);

  static void esp_spp_cb(esp_spp_cb_event_t event, esp_spp_cb_param_t *param);

 protected:
  bool init_bluetooth_();
  void send_frame_(const uint8_t *payload, size_t len);
  void flush_tx_queue_();
  void send_ack_(uint8_t group, uint8_t cmd);
  void send_hello_response_();
  void send_sync_complete_();
  void parse_rx_buffer_();
  void handle_frame_(uint8_t group, uint8_t cmd, const uint8_t *params, size_t param_len);
  void publish_light_state_();

  uint8_t peer_bd_addr_[6]{0, 0, 0, 0, 0, 0};
  uint8_t spp_channel_{1};
  bool keep_bt_alive_{true};

  // Protected by state_mutex_ (shared with Bluedroid BTC callback task)
  std::mutex state_mutex_;
  std::vector<uint8_t> rx_queue_;
  uint32_t handle_{0};
  bool connected_{false};
  bool connecting_{false};
  bool pending_connect_{false};
  bool connection_event_dirty_{false};
  bool last_open_failed_{false};
  bool tx_congested_{false};
  bool tx_in_flight_{false};

  // Main-loop-only state
  std::vector<uint8_t> rx_buffer_;
  std::deque<std::vector<uint8_t>> tx_queue_;
  bool bt_initialized_{false};
  bool bt_enabled_{true};
  bool handshake_done_{false};
  bool quick_reconnect_{false};
  bool clock_sync_requested_{false};
  bool clock_synced_ok_{false};
  uint32_t last_bt_init_try_ms_{0};
  uint32_t last_reconnect_try_ms_{0};
  uint32_t last_tx_sent_ms_{0};
  uint32_t last_clock_try_ms_{0};

  // Device state mirrored from LSX-70
  bool device_light_on_{false};
  bool has_light_power_{false};
  uint8_t device_light_level_{1};
  bool has_light_level_{false};
  bool device_audio_on_{true};
  bool has_audio_power_{false};
  uint8_t light_min_{1};
  uint8_t light_max_{5};
  uint8_t volume_max_{60};
  bool updating_light_from_device_{false};

#ifdef USE_LIGHT
  YamahaLSXLight *light_output_{nullptr};
#endif
#ifdef USE_SWITCH
  YamahaLSXPowerSwitch *power_switch_{nullptr};
  YamahaLSXConnectionSwitch *bt_connection_switch_{nullptr};
#endif
#ifdef USE_NUMBER
  YamahaLSXVolumeNumber *volume_number_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *connected_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *charging_binary_sensor_{nullptr};
#endif
#ifdef USE_SENSOR
  sensor::Sensor *battery_level_sensor_{nullptr};
#endif
#ifdef USE_TIME
  time::RealTimeClock *time_{nullptr};
#endif
};

extern YamahaLSXHub *global_yamaha_hub;

}  // namespace yamaha_lsx
}  // namespace esphome
