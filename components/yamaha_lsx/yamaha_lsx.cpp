#include "yamaha_lsx.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace esphome {
namespace yamaha_lsx {

static const char *const TAG = "yamaha_lsx";
static constexpr size_t MAX_RX_BUFFER_BYTES = 2048;

YamahaLSXHub *global_yamaha_hub = nullptr;

static std::string format_hex(const uint8_t *data, size_t len) {
  std::string out;
  out.reserve(len * 3);
  char buf[4];
  for (size_t i = 0; i < len; i++) {
    snprintf(buf, sizeof(buf), i + 1 < len ? "%02X " : "%02X", data[i]);
    out += buf;
  }
  return out;
}

#ifdef USE_LIGHT
light::LightTraits YamahaLSXLight::get_traits() {
  auto traits = light::LightTraits();
  traits.set_supported_color_modes({light::ColorMode::BRIGHTNESS});
  return traits;
}

void YamahaLSXLight::write_state(light::LightState *state) {
  if (this->parent_ == nullptr || this->parent_->is_updating_light_from_device()) {
    return;
  }

  bool is_on = state->remote_values.is_on();
  float brightness = state->remote_values.get_brightness();
  uint8_t min_lvl = this->parent_->get_light_min();
  uint8_t max_lvl = this->parent_->get_light_max();
  int level = (int) lroundf(brightness * (float) max_lvl);
  if (level < min_lvl) level = min_lvl;
  if (level > max_lvl) level = max_lvl;

  uint32_t now = millis();
  if (this->has_last_tx_ && is_on == this->last_tx_on_ && (!is_on || level == this->last_tx_level_) &&
      (now - this->last_tx_ms_) < 150) {
    return;
  }

  this->has_last_tx_ = true;
  this->last_tx_on_ = is_on;
  this->last_tx_level_ = (uint8_t) level;
  this->last_tx_ms_ = now;

  this->parent_->send_light_command(is_on, (uint8_t) level);
}
#endif

#ifdef USE_SWITCH
void YamahaLSXPowerSwitch::write_state(bool state) {
  if (this->parent_ == nullptr) return;
  if (this->parent_->send_audio_power(state)) {
    this->publish_state(state);
  } else {
    this->publish_state(!state);
  }
}
#endif

#ifdef USE_NUMBER
void YamahaLSXVolumeNumber::control(float value) {
  if (this->parent_ == nullptr) return;
  int vol = (int) lroundf(value);
  int vmax = this->parent_->get_volume_max();
  if (vol < 0) vol = 0;
  if (vol > vmax) vol = vmax;
  this->parent_->send_volume((uint8_t) vol);
  this->publish_state((float) vol);
}
#endif

void YamahaLSXHub::set_mac_address(const std::array<uint8_t, 6> &mac) {
  std::copy(mac.begin(), mac.end(), this->peer_bd_addr_);
}

void YamahaLSXHub::setup() {
  global_yamaha_hub = this;
  this->rx_buffer_.reserve(256);
#ifdef USE_BINARY_SENSOR
  if (this->connected_binary_sensor_ != nullptr) {
    this->connected_binary_sensor_->publish_state(false);
  }
#endif
  ESP_LOGI(TAG, "Yamaha LSX Hub: oczekiwanie na start Bluetooth Classic SPP...");
}

bool YamahaLSXHub::init_bluetooth_() {
  esp_err_t ret;
  ESP_LOGI(TAG, "Inicjalizacja stosu Bluetooth Classic (SPP)...");

  esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  if ((ret = esp_bt_controller_init(&bt_cfg)) != ESP_OK) {
    ESP_LOGE(TAG, "esp_bt_controller_init failed: %d", ret);
    return false;
  }
  if ((ret = esp_bt_controller_enable(ESP_BT_MODE_BTDM)) != ESP_OK) {
    ESP_LOGE(TAG, "esp_bt_controller_enable failed: %d", ret);
    return false;
  }
  if ((ret = esp_bluedroid_init()) != ESP_OK) {
    ESP_LOGE(TAG, "esp_bluedroid_init failed: %d", ret);
    return false;
  }
  if ((ret = esp_bluedroid_enable()) != ESP_OK) {
    ESP_LOGE(TAG, "esp_bluedroid_enable failed: %d", ret);
    return false;
  }
  if ((ret = esp_spp_register_callback(YamahaLSXHub::esp_spp_cb)) != ESP_OK) {
    ESP_LOGE(TAG, "esp_spp_register_callback failed: %d", ret);
    return false;
  }

  esp_spp_cfg_t bt_spp_cfg = {
      .mode = ESP_SPP_MODE_CB,
      .enable_l2cap_ertm = true,
      .tx_buffer_size = 0,
  };
  if ((ret = esp_spp_enhanced_init(&bt_spp_cfg)) != ESP_OK) {
    ESP_LOGE(TAG, "esp_spp_enhanced_init failed: %d", ret);
    return false;
  }

  ESP_LOGI(TAG, "Bluetooth Classic (SPP) gotowy");
  return true;
}

void YamahaLSXHub::connect() {
  if (!this->bt_initialized_) {
    return;
  }
  uint8_t channel = this->spp_channel_;
  uint8_t addr[6];
  {
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    if (this->connected_ || this->connecting_) {
      return;
    }
    this->connecting_ = true;
    memcpy(addr, this->peer_bd_addr_, 6);
  }
  this->last_reconnect_try_ms_ = millis();
  ESP_LOGI(TAG, "Łączenie z Yamaha LSX (%02X:%02X:%02X:%02X:%02X:%02X, kanał SPP %u)...",
           addr[0], addr[1], addr[2], addr[3], addr[4], addr[5], channel);
  esp_err_t ret = esp_spp_connect(ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER, channel, addr);
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "esp_spp_connect błąd: %d", ret);
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    this->connecting_ = false;
  }
}

void YamahaLSXHub::esp_spp_cb(esp_spp_cb_event_t event, esp_spp_cb_param_t *param) {
  auto *hub = global_yamaha_hub;
  if (hub == nullptr) return;

  switch (event) {
    case ESP_SPP_INIT_EVT: {
      std::lock_guard<std::mutex> lock(hub->state_mutex_);
      hub->pending_connect_ = true;
      break;
    }

    case ESP_SPP_OPEN_EVT: {
      std::lock_guard<std::mutex> lock(hub->state_mutex_);
      hub->connecting_ = false;
      hub->tx_congested_ = false;
      hub->tx_in_flight_ = false;
      if (param->open.status == ESP_SPP_SUCCESS) {
        hub->connected_ = true;
        hub->handle_ = param->open.handle;
        hub->last_open_failed_ = false;
        hub->rx_queue_.clear();
      } else {
        hub->connected_ = false;
        hub->handle_ = 0;
        hub->last_open_failed_ = true;
      }
      hub->connection_event_dirty_ = true;
      break;
    }

    case ESP_SPP_CLOSE_EVT: {
      std::lock_guard<std::mutex> lock(hub->state_mutex_);
      hub->connecting_ = false;
      hub->connected_ = false;
      hub->handle_ = 0;
      hub->tx_congested_ = false;
      hub->tx_in_flight_ = false;
      hub->last_open_failed_ = false;
      hub->connection_event_dirty_ = true;
      break;
    }

    case ESP_SPP_WRITE_EVT: {
      std::lock_guard<std::mutex> lock(hub->state_mutex_);
      hub->tx_in_flight_ = false;
      hub->tx_congested_ = param->write.cong;
      break;
    }

    case ESP_SPP_CONG_EVT: {
      std::lock_guard<std::mutex> lock(hub->state_mutex_);
      hub->tx_congested_ = param->cong.cong;
      break;
    }

    case ESP_SPP_DATA_IND_EVT: {
      if (param->data_ind.len > 0 && param->data_ind.data != nullptr) {
        std::lock_guard<std::mutex> lock(hub->state_mutex_);
        if (hub->rx_queue_.size() + param->data_ind.len <= MAX_RX_BUFFER_BYTES) {
          hub->rx_queue_.insert(hub->rx_queue_.end(),
                                param->data_ind.data,
                                param->data_ind.data + param->data_ind.len);
        }
      }
      break;
    }

    default:
      break;
  }
}

void YamahaLSXHub::loop() {
  uint32_t now = millis();

  if (!this->bt_initialized_) {
    if (now - this->last_bt_init_try_ms_ > 5000) {
      this->last_bt_init_try_ms_ = now;
      if (this->init_bluetooth_()) {
        this->bt_initialized_ = true;
      }
    }
    return;
  }

  bool do_connect = false;
  bool conn_dirty = false;
  bool is_conn = false;
  bool is_connecting = false;
  bool open_failed = false;
  uint32_t cur_handle = 0;
  std::vector<uint8_t> chunk;

  {
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    if (this->pending_connect_) {
      this->pending_connect_ = false;
      do_connect = true;
    }
    if (this->connection_event_dirty_) {
      this->connection_event_dirty_ = false;
      conn_dirty = true;
    }
    is_conn = this->connected_;
    is_connecting = this->connecting_;
    open_failed = this->last_open_failed_;
    cur_handle = this->handle_;
    if (!this->rx_queue_.empty()) {
      chunk.swap(this->rx_queue_);
    }
  }

  if (conn_dirty) {
    if (is_conn) {
      ESP_LOGI(TAG, "POŁĄCZONO SPP! Handle: %lu", (unsigned long) cur_handle);
      this->rx_buffer_.clear();
      this->tx_queue_.clear();
      this->handshake_done_ = false;
      this->clock_sync_requested_ = false;
      this->clock_synced_ok_ = false;
      this->has_light_power_ = false;
      this->has_light_level_ = false;
      this->has_audio_power_ = false;
    } else {
      if (open_failed) {
        ESP_LOGW(TAG, "Połączenie SPP nieudane — ponowię za 10 s");
      } else {
        ESP_LOGW(TAG, "Rozłączono SPP — ponowię za 10 s");
      }
      this->rx_buffer_.clear();
      this->tx_queue_.clear();
      this->handshake_done_ = false;
      this->clock_sync_requested_ = false;
      this->clock_synced_ok_ = false;
      this->cancel_timeout("send_dimmer");
      this->cancel_timeout("send_light_off");
      this->cancel_timeout("retry_off");
      this->cancel_timeout("sync_clock");
      this->last_reconnect_try_ms_ = now;
    }
#ifdef USE_BINARY_SENSOR
    if (this->connected_binary_sensor_ != nullptr) {
      this->connected_binary_sensor_->publish_state(is_conn);
    }
#endif
  }

  if (do_connect) {
    this->connect();
  } else if (!is_conn && !is_connecting) {
    uint32_t retry_wait = this->quick_reconnect_ ? 500 : 10000;
    if (now - this->last_reconnect_try_ms_ >= retry_wait) {
      this->quick_reconnect_ = false;
      this->connect();
    }
  }

  if (!chunk.empty()) {
    if (this->rx_buffer_.size() + chunk.size() > MAX_RX_BUFFER_BYTES) {
      ESP_LOGW(TAG, "Przepełnienie bufora RX — czyszczenie");
      this->rx_buffer_.clear();
    }
    this->rx_buffer_.insert(this->rx_buffer_.end(), chunk.begin(), chunk.end());
    this->parse_rx_buffer_();
  }

  if (is_conn) {
    this->flush_tx_queue_();
    if (this->handshake_done_ && this->clock_sync_requested_ && !this->clock_synced_ok_ &&
        (now - this->last_clock_try_ms_ >= 10000)) {
      this->last_clock_try_ms_ = now;
      this->sync_clock();
    }
  }
}

void YamahaLSXHub::send_frame_(const uint8_t *payload, size_t len) {
  if (!this->is_connected() || len == 0 || len > 64) return;

  std::vector<uint8_t> frame(len + 4);
  frame[0] = 0xCC;
  frame[1] = 0xAA;
  frame[2] = (uint8_t) len;
  memcpy(&frame[3], payload, len);

  uint32_t sum = frame[2];
  for (size_t i = 0; i < len; i++) {
    sum += payload[i];
  }
  frame[len + 3] = (uint8_t) ((256 - (sum & 0xFF)) & 0xFF);

  if (this->tx_queue_.size() >= 32) {
    ESP_LOGW(TAG, "Kolejka TX pełna — odrzucam najstarszą ramkę");
    this->tx_queue_.pop_front();
  }
  this->tx_queue_.push_back(std::move(frame));
}

void YamahaLSXHub::flush_tx_queue_() {
  if (this->tx_queue_.empty()) return;

  uint32_t now = millis();
  uint32_t h = 0;
  {
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    if (!this->connected_ || this->handle_ == 0 || this->tx_congested_) {
      return;
    }
    if (this->tx_in_flight_ && (now - this->last_tx_sent_ms_) < 200) {
      return;
    }
    if ((now - this->last_tx_sent_ms_) < 15) {
      return;
    }
    h = this->handle_;
    this->tx_in_flight_ = true;
  }

  std::vector<uint8_t> frame = std::move(this->tx_queue_.front());
  this->tx_queue_.pop_front();
  this->last_tx_sent_ms_ = now;

  bool is_ack = (frame.size() >= 5 && frame[3] == 0x00 && frame[4] == 0x00);
  if (is_ack) {
    ESP_LOGV(TAG, "TX ACK: %s", format_hex(frame.data(), frame.size()).c_str());
  } else {
    ESP_LOGD(TAG, "TX: %s", format_hex(frame.data(), frame.size()).c_str());
  }

  esp_err_t ret = esp_spp_write(h, (int) frame.size(), frame.data());
  if (ret != ESP_OK) {
    ESP_LOGW(TAG, "esp_spp_write błąd: %d", ret);
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    this->tx_in_flight_ = false;
  }
}

void YamahaLSXHub::send_ack_(uint8_t group, uint8_t cmd) {
  uint8_t payload[5] = {0x00, 0x00, group, cmd, 0x00};
  this->send_frame_(payload, sizeof(payload));
}

void YamahaLSXHub::send_hello_response_() {
  // Exact DTA Controller client hello captured from Yamaha LSX-70
  static const uint8_t payload[10] = {0x00, 0x02, 0x02, 0x10, 0x00, 0x00, 0x01, 0x02, 0x06, 0x00};
  this->send_frame_(payload, sizeof(payload));
}

void YamahaLSXHub::send_sync_complete_() {
  static const uint8_t payload[2] = {0x00, 0x03};
  this->send_frame_(payload, sizeof(payload));
}

void YamahaLSXHub::parse_rx_buffer_() {
  while (this->rx_buffer_.size() >= 4) {
    // Find header CC AA
    size_t pos = 0;
    while (pos + 1 < this->rx_buffer_.size() &&
           !(this->rx_buffer_[pos] == 0xCC && this->rx_buffer_[pos + 1] == 0xAA)) {
      pos++;
    }
    if (pos > 0) {
      this->rx_buffer_.erase(this->rx_buffer_.begin(), this->rx_buffer_.begin() + pos);
    }
    if (this->rx_buffer_.size() < 4) {
      break;
    }

    uint8_t plen = this->rx_buffer_[2];
    if (plen < 2 || plen > 64) {
      this->rx_buffer_.erase(this->rx_buffer_.begin(), this->rx_buffer_.begin() + 2);
      continue;
    }

    size_t frame_len = (size_t) plen + 4;
    if (this->rx_buffer_.size() < frame_len) {
      break;  // Wait for more bytes
    }

    uint32_t sum = 0;
    for (size_t i = 2; i < frame_len - 1; i++) {
      sum += this->rx_buffer_[i];
    }
    uint8_t expected_cs = (uint8_t) ((256 - (sum & 0xFF)) & 0xFF);
    if (expected_cs != this->rx_buffer_[frame_len - 1]) {
      ESP_LOGW(TAG, "RX zła suma kontrolna (oczekiwano %02X, jest %02X): %s",
               expected_cs, this->rx_buffer_[frame_len - 1],
               format_hex(this->rx_buffer_.data(), frame_len).c_str());
      this->rx_buffer_.erase(this->rx_buffer_.begin(), this->rx_buffer_.begin() + 2);
      continue;
    }

    uint8_t group = this->rx_buffer_[3];
    uint8_t cmd = this->rx_buffer_[4];
    const uint8_t *params = &this->rx_buffer_[5];
    size_t param_len = (size_t) plen - 2;

    if (group == 0x00 && cmd == 0x00) {
      ESP_LOGV(TAG, "RX ACK: %s", format_hex(this->rx_buffer_.data(), frame_len).c_str());
    } else {
      ESP_LOGD(TAG, "RX: %s", format_hex(this->rx_buffer_.data(), frame_len).c_str());
    }

    // Copy params before erasing buffer
    std::vector<uint8_t> params_copy(params, params + param_len);
    this->rx_buffer_.erase(this->rx_buffer_.begin(), this->rx_buffer_.begin() + frame_len);

    this->handle_frame_(group, cmd, params_copy.data(), params_copy.size());
  }
}

void YamahaLSXHub::handle_frame_(uint8_t group, uint8_t cmd, const uint8_t *params, size_t param_len) {
  // 1. ACK from speaker — never ACK an ACK
  if (group == 0x00 && cmd == 0x00) {
    if (param_len >= 3 && params[0] == 0x00 && params[1] == 0x03 && !this->clock_sync_requested_) {
      this->clock_sync_requested_ = true;
      this->last_clock_try_ms_ = millis();
      this->set_timeout("sync_clock", 150, [this]() { this->sync_clock(); });
    }
    return;
  }

  // 2. Speaker Hello (00 01) — reply directly with client hello (00 02), no 00 00 ACK
  if (group == 0x00 && cmd == 0x01) {
    if (param_len >= 7) {
      ESP_LOGI(TAG, "Handshake 00 01 (model=%02X %02X) — wysyłam 00 02 (żądanie pełnego stanu)",
               params[5], params[6]);
    } else {
      ESP_LOGI(TAG, "Handshake 00 01 — wysyłam 00 02");
    }
    this->send_hello_response_();
    return;
  }

  // 3. Every other frame from speaker must be ACKed (matching DTA Controller behavior)
  this->send_ack_(group, cmd);

  // 4. End of initial state dump (00 03)
  if (group == 0x00 && cmd == 0x03) {
    ESP_LOGI(TAG, "Koniec zrzutu stanu początkowego (00 03) — potwierdzam gotowość");
    this->handshake_done_ = true;
    this->send_sync_complete_();
    this->publish_light_state_();
    return;
  }

  // 5. Light group (0x23)
  if (group == 0x23) {
    if (cmd == 0x01 && param_len >= 1) {
      this->device_light_on_ = (params[0] != 0x00);
      this->has_light_power_ = true;
      ESP_LOGI(TAG, "Status światła: %s", this->device_light_on_ ? "WŁĄCZONE" : "WYŁĄCZONE");
      if (!this->device_light_on_) {
        this->cancel_timeout("retry_off");
      }
      if (this->handshake_done_ || this->has_light_level_) {
        this->publish_light_state_();
      }
    } else if (cmd == 0x02 && param_len >= 2) {
      if (params[0] >= 1 && params[1] >= params[0]) {
        this->light_min_ = params[0];
        this->light_max_ = params[1];
        ESP_LOGI(TAG, "Zakres jasności lampy: %u..%u", this->light_min_, this->light_max_);
      }
    } else if (cmd == 0x04 && param_len >= 1) {
      uint8_t lvl = params[0];
      if (lvl >= this->light_min_ && lvl <= this->light_max_) {
        this->device_light_level_ = lvl;
        this->has_light_level_ = true;
        ESP_LOGI(TAG, "Poziom jasności lampy: %u/%u", this->device_light_level_, this->light_max_);
        if (this->handshake_done_ || this->has_light_power_) {
          this->publish_light_state_();
        }
      }
    }
    return;
  }

  // 6. Audio / Speaker group (0x01)
  if (group == 0x01) {
    if (cmd == 0x01 && param_len >= 1) {
      // Confirmed on LSX-70: 0x02 = Audio ON, 0x01 = Standby/OFF
      bool audio_on = (params[0] == 0x02);
      this->device_audio_on_ = audio_on;
      this->has_audio_power_ = true;
      ESP_LOGI(TAG, "Zasilanie audio: %s (raw=0x%02X)", audio_on ? "ON" : "STANDBY", params[0]);
#ifdef USE_SWITCH
      if (this->power_switch_ != nullptr) {
        this->power_switch_->publish_state(audio_on);
      }
#endif
    } else if (cmd == 0x02 && param_len >= 2) {
      if (params[1] > 0) {
        this->volume_max_ = params[1];
        ESP_LOGD(TAG, "Zakres głośności: %u..%u", params[0], this->volume_max_);
      }
    } else if (cmd == 0x03 && param_len >= 1) {
      uint8_t vol = params[0];
      ESP_LOGI(TAG, "Głośność głośnika: %u/%u", vol, this->volume_max_);
#ifdef USE_NUMBER
      if (this->volume_number_ != nullptr) {
        this->volume_number_->publish_state((float) vol);
      }
#endif
    } else {
      ESP_LOGD(TAG, "Audio/Info 01 %02X: %s", cmd, format_hex(params, param_len).c_str());
    }
    return;
  }

  // 7. System / Battery & Charging group (0x20)
  if (group == 0x20) {
    if (cmd == 0x02 && param_len >= 2) {
      // Confirmed on LSX-70: byte0 = battery level 0..10 (0..100%), byte1 = charger/AC (0=battery, 1=charging)
      int level_steps = params[0] > 10 ? 10 : (int) params[0];
      int battery_pct = level_steps * 10;
      bool charging = (params[1] != 0x00);
      ESP_LOGI(TAG, "Bateria: %d%% (raw=%u), Ładowanie: %s (raw=0x%02X)",
               battery_pct, params[0], charging ? "TAK" : "NIE", params[1]);
#ifdef USE_SENSOR
      if (this->battery_level_sensor_ != nullptr) {
        this->battery_level_sensor_->publish_state((float) battery_pct);
      }
#endif
#ifdef USE_BINARY_SENSOR
      if (this->charging_binary_sensor_ != nullptr) {
        this->charging_binary_sensor_->publish_state(charging);
      }
#endif
    } else {
      ESP_LOGD(TAG, "System 20 %02X: %s", cmd, format_hex(params, param_len).c_str());
    }
    return;
  }

  // 8. Other groups (10=device info, 22=timers, 24=notifications)
  ESP_LOGD(TAG, "Inna ramka %02X %02X (%u B): %s", group, cmd, (unsigned) param_len,
           format_hex(params, param_len).c_str());
}

void YamahaLSXHub::publish_light_state_() {
#ifdef USE_LIGHT
  if (this->light_output_ == nullptr || this->light_output_->get_light_state() == nullptr) {
    return;
  }
  this->light_output_->reset_tx_dedup();
  auto *ls = this->light_output_->get_light_state();
  float target_brightness = (float) this->device_light_level_ / (float) this->light_max_;
  bool cur_on = ls->remote_values.is_on();
  float cur_br = ls->remote_values.get_brightness();

  if (cur_on == this->device_light_on_ && (!this->device_light_on_ || fabsf(cur_br - target_brightness) < 0.02f)) {
    return;
  }

  this->updating_light_from_device_ = true;
  auto call = ls->make_call();
  call.set_state(this->device_light_on_);
  if (this->device_light_on_) {
    call.set_brightness(target_brightness);
  }
  call.set_transition_length(0);
  call.perform();
  this->updating_light_from_device_ = false;
#endif
}

void YamahaLSXHub::send_light_command(bool is_on, uint8_t level) {
  this->cancel_timeout("send_dimmer");
  this->cancel_timeout("send_light_off");
  this->cancel_timeout("retry_off");

  if (!this->is_connected()) {
    ESP_LOGW(TAG, "Brak połączenia SPP — próbuję połączyć...");
    this->connect();
    return;
  }

  if (!is_on) {
    auto send_off_now = [this]() {
      if (!this->is_connected()) return;
      ESP_LOGI(TAG, "Komenda TX: Światło OFF");
      uint8_t p[3] = {0x23, 0x01, 0x00};
      this->send_frame_(p, sizeof(p));

      // Inteligentna jednorazowa ponowka tylko jesli glosnik nie potwierdzi OFF
      this->set_timeout("retry_off", 1200, [this]() {
        if (this->is_connected() && this->device_light_on_) {
          ESP_LOGW(TAG, "Brak potwierdzenia OFF — ponawiam raz");
          uint8_t retry_p[3] = {0x23, 0x01, 0x00};
          this->send_frame_(retry_p, sizeof(retry_p));
        }
      });
    };

    if (this->keep_bt_alive_ && this->has_audio_power_ && !this->device_audio_on_) {
      ESP_LOGI(TAG, "keep_bt_alive: budzę audio przed wyłączeniem światła, aby zachować BT");
      uint8_t p_wake[3] = {0x01, 0x01, 0x02};
      this->send_frame_(p_wake, sizeof(p_wake));
      this->set_timeout("send_light_off", 250, send_off_now);
    } else {
      send_off_now();
    }
  } else {
    if (level < this->light_min_) level = this->light_min_;
    if (level > this->light_max_) level = this->light_max_;

    if (!this->device_light_on_ || !this->has_light_power_) {
      ESP_LOGI(TAG, "Komenda TX: Światło ON + Jasność %u/%u", level, this->light_max_);
      uint8_t p_on[3] = {0x23, 0x01, 0x01};
      this->send_frame_(p_on, sizeof(p_on));

      if (!this->has_light_level_ || level != this->device_light_level_) {
        this->set_timeout("send_dimmer", 150, [this, level]() {
          if (this->is_connected()) {
            uint8_t p_dim[3] = {0x23, 0x04, level};
            this->send_frame_(p_dim, sizeof(p_dim));
          }
        });
      }
    } else {
      ESP_LOGI(TAG, "Komenda TX: Jasność %u/%u", level, this->light_max_);
      uint8_t p_dim[3] = {0x23, 0x04, level};
      this->send_frame_(p_dim, sizeof(p_dim));
    }
  }
}

bool YamahaLSXHub::send_audio_power(bool on) {
  if (!this->is_connected()) {
    ESP_LOGW(TAG, "Brak połączenia SPP — nie można zmienić zasilania audio");
    return false;
  }
  if (!on && this->keep_bt_alive_ && this->has_light_power_ && !this->device_light_on_) {
    ESP_LOGW(TAG, "keep_bt_alive: blokuję wyłączenie audio przy wyłączonym świetle, aby nie uśpić BT");
    return false;
  }
  // Confirmed on LSX-70: 0x02 = Audio ON, 0x01 = Standby/OFF
  uint8_t p[3] = {0x01, 0x01, on ? (uint8_t) 0x02 : (uint8_t) 0x01};
  ESP_LOGI(TAG, "Komenda TX: Audio %s", on ? "ON" : "STANDBY");
  this->send_frame_(p, sizeof(p));
  return true;
}

void YamahaLSXHub::send_volume(uint8_t volume) {
  if (!this->is_connected()) {
    ESP_LOGW(TAG, "Brak połączenia SPP — nie można zmienić głośności");
    return;
  }
  if (volume > this->volume_max_) volume = this->volume_max_;
  uint8_t p[3] = {0x01, 0x03, volume};
  ESP_LOGI(TAG, "Komenda TX: Głośność %u/%u", volume, this->volume_max_);
  this->send_frame_(p, sizeof(p));
}

void YamahaLSXHub::sync_clock() {
#ifdef USE_TIME
  if (this->time_ == nullptr || !this->is_connected()) return;
  auto now = this->time_->now();
  if (!now.is_valid() || now.year < 2000) {
    ESP_LOGW(TAG, "Czas jeszcze niezsynchronizowany — pomijam ustawienie zegara lampy");
    return;
  }
  // ESPTime::day_of_week is 1=Sun..7=Sat; Yamaha protocol uses 0=Sun..6=Sat
  uint8_t dow = (now.day_of_week >= 1 && now.day_of_week <= 7) ? (uint8_t) (now.day_of_week - 1) : 0;
  uint8_t p[9] = {
      0x20,
      0x01,
      (uint8_t) (now.year - 2000),
      (uint8_t) now.month,
      (uint8_t) now.day_of_month,
      (uint8_t) now.hour,
      (uint8_t) now.minute,
      (uint8_t) now.second,
      dow,
  };
  ESP_LOGI(TAG, "Synchronizacja zegara lampy: %04d-%02d-%02d %02d:%02d:%02d (dow=%u)",
           now.year, now.month, now.day_of_month, now.hour, now.minute, now.second, dow);
  this->send_frame_(p, sizeof(p));
  this->clock_synced_ok_ = true;
#endif
}

void YamahaLSXHub::request_resync() {
  uint32_t h = 0;
  {
    std::lock_guard<std::mutex> lock(this->state_mutex_);
    if (this->connected_ && this->handle_ != 0) {
      h = this->handle_;
    }
  }
  if (h != 0) {
    ESP_LOGI(TAG, "Odświeżanie stanu LSX (szybki reconnect SPP)...");
    this->quick_reconnect_ = true;
    esp_spp_disconnect(h);
  } else {
    this->connect();
  }
}

void YamahaLSXHub::send_raw_payload(const std::vector<uint8_t> &payload) {
  if (!payload.empty()) {
    this->send_frame_(payload.data(), payload.size());
  }
}

void YamahaLSXHub::dump_config() {
  ESP_LOGCONFIG(TAG, "Yamaha LSX Hub (dwustronny SPP):");
  ESP_LOGCONFIG(TAG, "  MAC: %02X:%02X:%02X:%02X:%02X:%02X (kanał SPP %u)",
                this->peer_bd_addr_[0], this->peer_bd_addr_[1], this->peer_bd_addr_[2],
                this->peer_bd_addr_[3], this->peer_bd_addr_[4], this->peer_bd_addr_[5],
                this->spp_channel_);
  ESP_LOGCONFIG(TAG, "  Status SPP: %s, keep_bt_alive: %s",
                this->is_connected() ? "POŁĄCZONY" : "ROZŁĄCZONY",
                this->keep_bt_alive_ ? "TAK" : "NIE");
}

}  // namespace yamaha_lsx
}  // namespace esphome
