#pragma once
#include "onx_gesture.h"
#include "onx_light_state.h"
#include "onx_memory.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <utility>

#include <ArduinoJson.h>
#include "onx_timer_state.h"
#include "onx_sensor_view.h"
#include "onx_control_state.h"
#include "onx_icon_state.h"
#include "onx_media_state.h"
#include "onx_recovery_state.h"
#include "onx_subscriptions.h"
#include <set>
#include "esphome.h"
#include "esphome/components/api/api_server.h"
#include "esphome/components/select/select.h"
#ifdef USE_LVGL
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#endif

namespace custom_logic_entity_sub {

static const char *const TAG = "CustomLogicEntitySub";
static constexpr uint32_t NORMAL_LIGHT_FEEDBACK_SETTLE_MS = 1113;

struct NormalLightFeedbackWindow {
  uint32_t deadline_ms{0};
  uint8_t target_mask{0};
  bool target_power{false};
  int target_brightness_pct{-1};
  int target_color_temperature_kelvin{-1};
  int target_rgb_tick{-1};
  bool pending_power{false};
  std::string pending_state{};
  bool pending_brightness{false};
  std::string pending_brightness_value{};
  bool pending_color_temperature{false};
  std::string pending_color_temperature_value{};
  bool pending_rgb{false};
  std::string pending_hs_color_value{};
  bool pending_supported_color_modes{false};
  std::string pending_supported_color_modes_value{};
  bool pending_min_color_temp_kelvin{false};
  std::string pending_min_color_temp_kelvin_value{};
  bool pending_max_color_temp_kelvin{false};
  std::string pending_max_color_temp_kelvin_value{};
  bool pending_min_mireds{false};
  std::string pending_min_mireds_value{};
  bool pending_max_mireds{false};
  std::string pending_max_mireds_value{};
};

static onx_memory::PagedArray<NormalLightFeedbackWindow, custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT>
    normal_light_feedback_windows{};

inline bool normal_light_feedback_window_active(size_t ui_slot) {
  const auto *window = normal_light_feedback_windows.find(ui_slot);
  if (window == nullptr) {
    return false;
  }
  return static_cast<int32_t>(window->deadline_ms - millis()) > 0;
}

inline void begin_normal_light_feedback_window(size_t ui_slot, uint8_t target_mask, bool target_power,
                                               int target_value) {
  if (ui_slot >= normal_light_feedback_windows.size()) {
    return;
  }
  auto &window = normal_light_feedback_windows[ui_slot];
  window.deadline_ms = millis() + NORMAL_LIGHT_FEEDBACK_SETTLE_MS;
  window.target_mask |= target_mask;
  window.target_power = target_power;
  window.pending_power = false;
  window.pending_state.clear();
  if ((target_mask & custom_logic::NORMAL_LIGHT_FEEDBACK_BRIGHTNESS) != 0) {
    window.target_brightness_pct = std::clamp(target_value, 0, 100);
    window.pending_brightness = false;
    window.pending_brightness_value.clear();
  }
  if ((target_mask & custom_logic::NORMAL_LIGHT_FEEDBACK_COLOR_TEMPERATURE) != 0) {
    window.target_color_temperature_kelvin = target_value;
    window.pending_color_temperature = false;
    window.pending_color_temperature_value.clear();
  }
  if ((target_mask & custom_logic::NORMAL_LIGHT_FEEDBACK_RGB) != 0) {
    window.target_rgb_tick = std::clamp(target_value, 0, esphome::onx_storage::RGB_TICKS - 1);
    window.pending_rgb = false;
    window.pending_hs_color_value.clear();
  }
}

inline void flush_normal_light_feedback_window(size_t ui_slot, const std::string &entity_id);

inline bool has_prefix(const std::string &value, const char *prefix) {
  return value.rfind(prefix, 0) == 0;
}

inline bool is_valid_entity_id(const std::string &entity_id) {
  if (entity_id.empty() || entity_id.size() > custom_logic::MAX_HA_ENTITY_ID_LENGTH ||
      entity_id.find('.') == std::string::npos) {
    return false;
  }
  for (char ch : entity_id) {
    if (std::iscntrl(static_cast<unsigned char>(ch)) || std::isspace(static_cast<unsigned char>(ch))) {
      return false;
    }
  }
  return true;
}

inline std::string entity_id_from_select(esphome::select::Select *select) {
  if (select == nullptr) {
    return "";
  }
  return custom_logic::extract_entity_id_from_device1_option(select->current_option().str());
}

inline const std::array<const char *, 9> &light_attributes() {
  static const std::array<const char *, 9> attrs{{
      "color_mode",
      "supported_color_modes",
      "min_color_temp_kelvin",
      "max_color_temp_kelvin",
      "min_mireds",
      "max_mireds",
      "brightness",
      "color_temp_kelvin",
      "hs_color",
  }};
  return attrs;
}

inline const std::array<const char *, 1> &cover_attributes() {
  static const std::array<const char *, 1> attrs{{"current_position"}};
  return attrs;
}

inline const std::array<const char *, 1> &automation_attributes() {
  static const std::array<const char *, 1> attrs{{"last_triggered"}};
  return attrs;
}

inline const std::array<const char *, 12> &weather_attributes() {
  static const std::array<const char *, 12> attrs{{"temperature", "temperature_unit", "humidity", "apparent_temperature", "wind_speed", "wind_speed_unit", "wind_bearing", "pressure", "pressure_unit", "visibility", "visibility_unit", "uv_index"}};
  return attrs;
}

inline onx_memory::PagedArray<std::string, onx_memory::ENTRY_COUNT> &automation_last_triggered_values() {
  static onx_memory::PagedArray<std::string, onx_memory::ENTRY_COUNT> values{};
  return values;
}

inline onx_memory::PagedArray<std::string, onx_memory::ENTRY_COUNT> &automation_last_triggered_entity_ids() {
  static onx_memory::PagedArray<std::string, onx_memory::ENTRY_COUNT> entity_ids{};
  return entity_ids;
}

inline bool parse_ha_datetime_epoch(const std::string &raw_value, time_t *epoch_out) {
  if (epoch_out == nullptr) {
    return false;
  }
  std::string value = raw_value;
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
    value = value.substr(1, value.size() - 2);
  }
  if (value.size() < 19 || value == "None" || value == "none" || value == "null" ||
      value == "unknown" || value == "unavailable") {
    return false;
  }

  std::string date_time = value.substr(0, 19);
  if (date_time[10] == 'T') {
    date_time[10] = ' ';
  }
  esphome::ESPTime parsed{};
  parsed.day_of_week = 1;
  parsed.day_of_year = 1;
  if (!esphome::ESPTime::strptime(date_time, parsed)) {
    return false;
  }
  parsed.recalc_timestamp_utc(false);
  if (parsed.timestamp < 0) {
    return false;
  }

  size_t suffix = 19;
  if (suffix < value.size() && value[suffix] == '.') {
    suffix++;
    while (suffix < value.size() && value[suffix] >= '0' && value[suffix] <= '9') {
      suffix++;
    }
  }
  int32_t offset_seconds = 0;
  if (suffix < value.size() && (value[suffix] == '+' || value[suffix] == '-')) {
    const int sign = value[suffix] == '+' ? 1 : -1;
    if (suffix + 5 >= value.size() || value[suffix + 3] != ':') {
      return false;
    }
    const char hour_tens = value[suffix + 1];
    const char hour_ones = value[suffix + 2];
    const char minute_tens = value[suffix + 4];
    const char minute_ones = value[suffix + 5];
    if (hour_tens < '0' || hour_tens > '9' || hour_ones < '0' || hour_ones > '9' ||
        minute_tens < '0' || minute_tens > '9' || minute_ones < '0' || minute_ones > '9') {
      return false;
    }
    const int hours = (hour_tens - '0') * 10 + (hour_ones - '0');
    const int minutes = (minute_tens - '0') * 10 + (minute_ones - '0');
    if (hours > 23 || minutes > 59) {
      return false;
    }
    offset_seconds = sign * (hours * 3600 + minutes * 60);
  }
  *epoch_out = parsed.timestamp - offset_seconds;
  return true;
}

inline int64_t civil_day_number(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned year_of_era = static_cast<unsigned>(year - era * 400);
  const unsigned adjusted_month = month > 2 ? month - 3 : month + 9;
  const unsigned day_of_year = (153 * adjusted_month + 2) / 5 + day - 1;
  const unsigned day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
  return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(day_of_era) - 719468;
}

inline int64_t floor_mod(int64_t value, int64_t divisor) {
  const int64_t remainder = value % divisor;
  return remainder < 0 ? remainder + divisor : remainder;
}

inline int js_round(double value) {
  return static_cast<int>(std::floor(value + 0.5));
}

inline std::string format_english_relative_time(int value, const char *unit) {
  const std::string unit_text(unit);
  if (value == 0) {
    if (unit_text == "second") return "now";
    if (unit_text == "day") return "today";
    if (unit_text == "week") return "this week";
    if (unit_text == "month") return "this month";
    if (unit_text == "year") return "this year";
  }
  if (value == -1) {
    if (unit_text == "day") return "yesterday";
    if (unit_text == "week") return "last week";
    if (unit_text == "month") return "last month";
    if (unit_text == "year") return "last year";
  }
  if (value == 1) {
    if (unit_text == "day") return "tomorrow";
    if (unit_text == "week") return "next week";
    if (unit_text == "month") return "next month";
    if (unit_text == "year") return "next year";
  }

  const int magnitude = value < 0 ? -value : value;
  const std::string quantity = std::to_string(magnitude) + " " + unit_text + (magnitude == 1 ? "" : "s");
  return value < 0 ? quantity + " ago" : "in " + quantity;
}

inline bool is_missing_ha_datetime(const std::string &raw_value) {
  std::string value = raw_value;
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
    value = value.substr(1, value.size() - 2);
  }
  return value.empty() || value == "None" || value == "none" || value == "null" ||
         value == "unknown" || value == "unavailable";
}

inline std::string automation_last_triggered_relative_text(size_t ui_slot, const std::string &entity_id,
                                                           time_t now_epoch) {
  if (ui_slot >= automation_last_triggered_values().size() ||
      automation_last_triggered_entity_ids()[ui_slot] != entity_id) {
    return "Never";
  }
  const std::string &raw_value = automation_last_triggered_values()[ui_slot];
  if (is_missing_ha_datetime(raw_value)) {
    return "Never";
  }
  time_t epoch = 0;
  if (!parse_ha_datetime_epoch(raw_value, &epoch)) {
    return "Invalid date";
  }
  const esphome::ESPTime from = esphome::ESPTime::from_epoch_local(epoch);
  const esphome::ESPTime to = esphome::ESPTime::from_epoch_local(now_epoch);
  if (!from.is_valid() || !to.is_valid()) {
    return "Invalid date";
  }

  const double seconds = static_cast<double>(epoch - now_epoch);
  if (std::fabs(seconds) < 59.0) {
    return format_english_relative_time(js_round(seconds), "second");
  }

  const double minutes = seconds / 60.0;
  if (std::fabs(minutes) < 59.0) {
    return format_english_relative_time(js_round(minutes), "minute");
  }

  const double hours = minutes / 60.0;
  if (std::fabs(hours) < 22.0) {
    return format_english_relative_time(js_round(hours), "hour");
  }

  const int64_t from_day = civil_day_number(from.year, from.month, from.day_of_month);
  const int64_t to_day = civil_day_number(to.year, to.month, to.day_of_month);
  const int days = static_cast<int>(from_day - to_day);
  if (days == 0) {
    return format_english_relative_time(js_round(hours), "hour");
  }
  if (std::abs(days) < 5) {
    return format_english_relative_time(days, "day");
  }

  // The UI is English, whose HA/Intl week starts on Sunday.
  const int64_t from_week = from_day - floor_mod(from_day + 4, 7);
  const int64_t to_week = to_day - floor_mod(to_day + 4, 7);
  const int weeks = static_cast<int>((from_week - to_week) / 7);
  if (weeks == 0) {
    return format_english_relative_time(days, "day");
  }
  if (std::abs(weeks) < 4) {
    return format_english_relative_time(weeks, "week");
  }

  const int years = from.year - to.year;
  const int months = years * 12 + from.month - to.month;
  if (months == 0) {
    return format_english_relative_time(weeks, "week");
  }
  if (std::abs(months) < 11 || years == 0) {
    return format_english_relative_time(months, "month");
  }
  return format_english_relative_time(years, "year");
}

// Runtime values are keyed by entity ID so compact slot reordering cannot mix feedback.
struct EntityDetailState {
  std::string entity_id, state, unit, current, target, low, high, modes, humidity;
  float light_hue{NAN},light_saturation{NAN};
  bool light_temperature{false};
  std::string volume, media_title, media_artist, picture, media_content_id, brightness, position;
  std::string apparent_temperature, wind_speed, wind_unit, wind_bearing, pressure, pressure_unit, visibility, visibility_unit, uv_index;
  struct ForecastDay { std::string date, condition, high, low, rain; };
  std::array<ForecastDay, 5> forecast{};
  int forecast_count{0}, weather_page{0};
  uint32_t forecast_requested_ms{0};
  bool forecast_requested{false}, forecast_pending{false}, forecast_failed{false};
  onx_media::Progress progress;
  std::string event_type, tones;
  std::string options, presets, preset, fan_modes, fan_mode, swing_modes, swing_mode, hswing_modes, hswing_mode;
  std::string percentage, oscillating, direction, sources, source, muted;
  uint32_t features{0}, received_ms{0};
  bool received{false}, available{false};
  bool media_player_off_transition_pending{false};
  std::string timer_duration, timer_remaining, timer_finishes_at, timer_name, timer_last_finish, timer_source;
  bool google_timer{false};
  std::string google_state;
  struct ExternalTimer { std::string name, status, duration, remaining, deadline, source; };
  std::vector<ExternalTimer> external_timers;
  float minimum{NAN}, maximum{NAN}, step{NAN}, humidity_min{NAN}, humidity_max{NAN};
};
static onx_memory::PagedArray<EntityDetailState, custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT> entity_details{};
static constexpr size_t COMPANION_TIMER_SLOTS = 4;
static std::array<EntityDetailState, COMPANION_TIMER_SLOTS> companion_timers{};

inline float detail_number(const std::string &value) {
  char *end = nullptr;
  const float result = strtof(value.c_str(), &end);
  return end != value.c_str() && *end == '\0' && std::isfinite(result) ? result : NAN;
}

inline EntityDetailState *entity_detail(const std::string &entity_id) {
  if (entity_id.empty()) return nullptr;
  for (size_t i = 0; i < entity_details.allocated_limit(); ++i)
    if (auto *detail = entity_details.find(i); detail != nullptr && detail->entity_id == entity_id) return detail;
  for (auto &detail : companion_timers)
    if (detail.entity_id == entity_id) return &detail;
  return nullptr;
}

inline const char *entity_offline_text(const std::string &entity_id) {
  const auto *detail = entity_detail(entity_id);
  return detail == nullptr || !detail->received ? "Waiting for initial data\nPress to retry"
                                               : "Entity unavailable\nPress to retry";
}

inline bool is_timer_detail(const std::string &entity_id) {
  const auto *detail = entity_detail(entity_id);
  return has_prefix(entity_id, "timer.") || (detail != nullptr && detail->google_timer);
}

inline bool is_voice_timer(const EntityDetailState *detail) {
  return detail != nullptr && detail->google_timer &&
         !onx_timer::stop_alarm_button(detail->timer_source).empty();
}

inline std::vector<onx_control::Command> control_commands;
inline std::string control_entity, control_setting, control_preview;
inline bool knob_control_domain(const std::string &id) {
  for (const char *domain : {"fan.", "number.", "input_number.", "select.", "input_select.", "scene.", "button.", "input_button."})
    if (has_prefix(id, domain)) return true;
  return false;
}
inline void cancel_controls() {
  control_commands.clear(); control_entity.clear(); control_setting.clear(); control_preview.clear();
  onx_playlist::browser.clear();
}
inline void select_control_entity(const std::string &id) {
  if (control_entity != id) { cancel_controls(); control_entity = id; }
}
inline std::string requested_value(const std::string &field, const std::string &actual) {
  for (const auto &command : control_commands) {
    const auto value = command.effective(field, actual);
    if (command.active && value != actual) return value;
  }
  return actual;
}
inline void request_control(const std::string &entity, const std::string &service,
                            std::vector<onx_control::Value> values) {
  // Independent controls retain their pending values (e.g. temperature + HVAC mode).
  // Mutually exclusive actions such as fan on/off supersede only the same field.
  for (auto &command : control_commands) {
    if (command.service == service) continue;
    bool overlaps = false;
    for (const auto &old : command.values) for (const auto &next : values)
      overlaps |= old.field == next.field;
    if (overlaps) command.cancel();
  }
  auto it = std::find_if(control_commands.begin(), control_commands.end(), [&](const onx_control::Command &c) {
    return c.service == service;
  });
  if (it == control_commands.end()) {
    it = std::find_if(control_commands.begin(), control_commands.end(), [](const onx_control::Command &c) { return !c.active && !c.failed; });
    if (it == control_commands.end()) { control_commands.emplace_back(); it = control_commands.end() - 1; }
  }
  it->request(entity, service, std::move(values), millis());
  if (onx_action_feedback::press_active) onx_action_feedback::requested(entity, service, millis());
}
inline std::string next_option(const std::string &raw, const std::string &current, int direction = 1) {
  const auto list = onx_control::options(raw);
  if (list.empty()) return "";
  auto found = std::find(list.begin(), list.end(), current);
  const int index = found == list.end() ? (direction > 0 ? -1 : 0) : found - list.begin();
  return list[(index + direction + static_cast<int>(list.size())) % list.size()];
}
inline std::string next_climate_mode(const std::string &entity_id) {
  const auto *detail = entity_detail(entity_id);
  if (detail == nullptr) return "";
  const auto current = control_entity == entity_id ? requested_value("state", detail->state) : detail->state;
  return next_option(detail->modes, current);
}

class DeviceSlotStateUpdater {
 public:
  static bool apply_timers_attribute(EntityDetailState &detail, const std::string &value) {
    const auto json = onx_timer::attribute_json(value);
    JsonDocument doc = custom_logic::make_psram_json_document();
    if (json.empty() || deserializeJson(doc, json) != DeserializationError::Ok || !doc.is<JsonArray>()) return false;
    // Prefer ringing, then earliest running, then paused timers.
    detail.external_timers.clear();
    JsonObjectConst best;
    int best_rank = 99;
    double best_finish = INFINITY;
    for (JsonObjectConst timer : doc.as<JsonArrayConst>()) {
      const std::string status = timer["status"] | "";
      const int rank = status == "ringing" ? 0 : (status == "set" || status == "running" || status == "active") ? 1 : status == "paused" ? 2 : 99;
      const double finish = timer["fire_time"].is<double>() ? timer["fire_time"].as<double>() : INFINITY;
      if (rank < 99 && detail.external_timers.size() < 8) {
        detail.external_timers.push_back({timer["label"] | "", rank == 0 ? "ringing" : rank == 1 ? "active" : "paused",
            timer["duration"] | "", timer["remaining"] | "", timer["local_time_iso"] | "", timer["source"] | ""});
      }
      if (rank < best_rank || (rank == best_rank && finish < best_finish)) { best = timer; best_rank = rank; best_finish = finish; }
    }
    detail.google_timer = true;
    detail.google_state = best_rank == 0 ? "ringing" : best_rank == 1 ? "active" : best_rank == 2 ? "paused" : "idle";
    detail.state = detail.google_state;
    detail.timer_duration = best["duration"] | "";
    detail.timer_remaining = best["remaining"] | "";
    detail.timer_finishes_at = best["local_time_iso"] | "";
    detail.timer_name = std::string(best["label"] | "").substr(0, 80);
    detail.timer_source = best["source"] | "";
    detail.available = detail.received = true;
    return true;
  }
  DeviceSlotStateUpdater(size_t slot, std::string entity_id) : slot_(slot), entity_id_(std::move(entity_id)) {}

  void on_state_changed(const std::string &field, esphome::StringRef raw_value) {
    const std::string value = raw_value.str();
    // ESP_LOGI(TAG, "%s entity=%s field=%s value=%s", this->slot_label_().c_str(), this->entity_id_.c_str(), field.c_str(),
    //          value.c_str());

    if (!this->storage_ready_()) {
      ESP_LOGW(TAG, "%s state ignored; normal UI storage is unavailable", this->slot_label_().c_str());
      return;
    }
    if (custom_logic::cached_device_entity_id(this->slot_) != this->entity_id_) return;
    if(field=="color_mode" && this->is_light_()) {
      auto &detail=entity_details[this->slot_];
      if(detail.entity_id!=this->entity_id_) {detail=EntityDetailState{};detail.entity_id=this->entity_id_;}
      detail.light_temperature=value=="color_temp";return;
    }
    if (field == "icon" || field == "device_class") {
      auto &icon = onx_icon_state::metadata[this->slot_];
      icon.bind(this->entity_id_);
      if (field == "icon") icon.runtime = onx_icon_state::valid_icon(value) ? value : "";
      else icon.device_class = value;
      return;
    }
    if (field == "state" && has_prefix(this->entity_id_, "weather.")) {
      auto &icon = onx_icon_state::metadata[this->slot_];
      icon.bind(this->entity_id_); icon.condition = value;
    }
    const size_t ui_slot = this->ui_slot_();
    const bool missing_state = field == "state" && (value.empty() || value == "unknown" ||
                                value == "unavailable" || value == "None" || value == "null");
    if (!missing_state && this->is_light_() && ui_slot != static_cast<size_t>(-1) &&
        this->defer_nonmatching_light_feedback_(ui_slot, field, value)) {
      return;
    }
    if (field == "state") {
      const bool stateless = has_prefix(this->entity_id_, "scene.") || has_prefix(this->entity_id_, "button.") || has_prefix(this->entity_id_, "input_button.");
      const bool online = !value.empty() && (value != "unknown" || stateless) && value != "unavailable" &&
                          value != "None" && value != "none" && value != "null";
      if (ui_slot == static_cast<size_t>(-1)) {
        // ESP_LOGI(TAG, "%s state ignored; no compact UI slot for entity=%s", this->slot_label_().c_str(),
        //          this->entity_id_.c_str());
        return;
      }
      custom_logic::set_normal_ui_device_online_state(ui_slot, online);
      auto &detail = entity_details[this->slot_];
      if (detail.entity_id != this->entity_id_) { detail = EntityDetailState{}; detail.entity_id = this->entity_id_; }
      if (has_prefix(this->entity_id_, "media_player.")) {
        if (value == "off") {
          // Ignore an initial or repeated off state. Only a transition from a
          // previously received non-off state should close an open player view.
          if (detail.received && detail.available && detail.state != "off")
            detail.media_player_off_transition_pending = true;
        } else {
          detail.media_player_off_transition_pending = false;
        }
      }
      detail.received = true; detail.available = online; detail.received_ms = millis();
      detail.state = detail.google_timer ? detail.google_state : value;
      if (!online && control_entity == this->entity_id_) cancel_controls();
      if (!online) {
        if (has_prefix(this->entity_id_, "media_player.")) detail.progress.set_state(value, millis());
        return;
      }
    }
    if (field == "brightness" || field == "current_position") {
      auto &detail = entity_details[this->slot_];
      if (detail.entity_id != this->entity_id_) { detail = EntityDetailState{}; detail.entity_id = this->entity_id_; }
      if (field == "brightness") detail.brightness = value;
      else detail.position = value;
    }
    if (has_prefix(this->entity_id_, "sensor.") || has_prefix(this->entity_id_, "binary_sensor.") ||
        has_prefix(this->entity_id_, "climate.") || has_prefix(this->entity_id_, "media_player.") || has_prefix(this->entity_id_, "script.") ||
        has_prefix(this->entity_id_, "weather.") || has_prefix(this->entity_id_, "timer.") || knob_control_domain(this->entity_id_)) {
      if (ui_slot == static_cast<size_t>(-1)) return;
      auto &detail = entity_details[this->slot_];
      if (detail.entity_id != this->entity_id_) {
        detail = EntityDetailState{};
        detail.entity_id = this->entity_id_;
      }
      if (field == "state") {
        if (has_prefix(this->entity_id_, "media_player.")) detail.progress.set_state(value, millis());
        detail.state = detail.google_timer ? detail.google_state : value;
      }
      else if (field == "timers") {
        if (!apply_timers_attribute(detail, value)) return;
        custom_logic::set_normal_ui_device_online_state(ui_slot, true);
      }
      else if (field == "duration") detail.timer_duration = value;
      else if (field == "remaining") detail.timer_remaining = value;
      else if (field == "finishes_at") { detail.timer_finishes_at = value; if (!value.empty() && value != "None") detail.timer_last_finish = value; }
      else if (field == "unit_of_measurement") detail.unit = value;
      else if (field == "media_duration") detail.progress.set_duration(detail_number(value));
      else if (field == "media_position") detail.progress.set_position(detail_number(value), millis());
      else if (field == "media_position_updated_at") {
        time_t stamp = 0;
        double epoch = NAN;
        if (parse_ha_datetime_epoch(value, &stamp)) {
          epoch = static_cast<double>(stamp);
          const size_t dot = value.find('.', 19);
          if (dot != std::string::npos) epoch += strtod(value.c_str() + dot, nullptr);
        }
        detail.progress.set_updated_at(epoch);
      }
      else if (field == "media_content_id") {
        if (detail.media_content_id != value) { detail.progress.new_track(); detail.media_content_id = value; }
      }
      else if (field == "volume_level") detail.volume = value;
      else if (field == "media_title") detail.media_title = value;
      else if (field == "media_artist") detail.media_artist = value;
      else if (field == "entity_picture") detail.picture = value;
      else if (field == "current_temperature") detail.current = value;
      else if (field == "temperature") detail.target = value;
      else if (field == "temperature_unit") detail.unit = value;
      else if (field == "apparent_temperature") detail.apparent_temperature = value;
      else if (field == "wind_speed") detail.wind_speed = value;
      else if (field == "wind_speed_unit") detail.wind_unit = value;
      else if (field == "wind_bearing") detail.wind_bearing = value;
      else if (field == "pressure") detail.pressure = value;
      else if (field == "pressure_unit") detail.pressure_unit = value;
      else if (field == "visibility") detail.visibility = value;
      else if (field == "visibility_unit") detail.visibility_unit = value;
      else if (field == "uv_index") detail.uv_index = value;
      else if (field == "humidity") detail.humidity = value;
      else if (field == "target_temp_low") detail.low = value;
      else if (field == "target_temp_high") detail.high = value;
      else if (field == "hvac_modes") detail.modes = value;
      else if (field == "options") detail.options = value;
      else if (field == "event_type") detail.event_type = value;
      else if (field == "available_tones") detail.tones = value;
      else if (field == "preset_modes") detail.presets = value;
      else if (field == "preset_mode") detail.preset = value;
      else if (field == "fan_modes") detail.fan_modes = value;
      else if (field == "fan_mode") detail.fan_mode = value;
      else if (field == "swing_modes") detail.swing_modes = value;
      else if (field == "swing_mode") detail.swing_mode = value;
      else if (field == "swing_horizontal_modes") detail.hswing_modes = value;
      else if (field == "swing_horizontal_mode") detail.hswing_mode = value;
      else if (field == "percentage") detail.percentage = value;
      else if (field == "oscillating") detail.oscillating = value;
      else if (field == "direction") detail.direction = value;
      else if (field == "source_list") detail.sources = value;
      else if (field == "source") detail.source = value;
      else if (field == "is_volume_muted") detail.muted = value;
      else if (field == "supported_features") detail.features = static_cast<uint32_t>(std::max(0.0f, detail_number(value)));
      else if (field == "min") detail.minimum = detail_number(value);
      else if (field == "max") detail.maximum = detail_number(value);
      else if (field == "step" || field == "percentage_step") detail.step = detail_number(value);
      else if (field == "min_humidity") detail.humidity_min = detail_number(value);
      else if (field == "max_humidity") detail.humidity_max = detail_number(value);
      else if (field == "min_temp") detail.minimum = detail_number(value);
      else if (field == "max_temp") detail.maximum = detail_number(value);
      else if (field == "target_temp_step") detail.step = detail_number(value);
      if (control_entity == this->entity_id_) {
        std::string feedback = value;
        if (field == "oscillating" || field == "is_volume_muted") {
          if (value == "True" || value == "true") feedback = "true";
          else if (value == "False" || value == "false") feedback = "false";
        }
        for (auto &command : control_commands) command.feedback(field, feedback);
      }
      return;
    }
    if (field == "state") {
      this->apply_power_or_cover_state_(value);
    } else if (field == "brightness") {
      this->apply_brightness_(value);
    } else if (field == "color_temp_kelvin") {
      this->apply_color_temperature_(value);
    } else if (field == "hs_color") {
      this->apply_hs_color_(value);
    } else if (field == "current_position") {
      this->apply_cover_position_(value);
    } else if (field == "last_triggered") {
      this->apply_automation_last_triggered_(value);
    } else if (field == "supported_color_modes") {
      this->apply_supported_color_modes_(value);
    } else if (field == "min_color_temp_kelvin") {
      this->apply_color_temp_range_(this->parse_int_(value, -1), -1);
    } else if (field == "max_color_temp_kelvin") {
      this->apply_color_temp_range_(-1, this->parse_int_(value, -1));
    } else if (field == "min_mireds") {
      this->apply_color_temp_range_(-1, this->kelvin_from_mired_(value));
    } else if (field == "max_mireds") {
      this->apply_color_temp_range_(this->kelvin_from_mired_(value), -1);
    }
  }

  void flush_deferred_light_feedback() {
    const size_t ui_slot = this->ui_slot_();
    if (!this->is_light_() || ui_slot == static_cast<size_t>(-1) ||
        normal_light_feedback_window_active(ui_slot)) {
      return;
    }
    auto &window = normal_light_feedback_windows[ui_slot];
    if (window.pending_power) {
      const std::string state = window.pending_state;
      window.pending_power = false;
      window.pending_state.clear();
      const bool online = !state.empty() && state != "unknown" && state != "unavailable";
      custom_logic::set_normal_ui_device_online_state(ui_slot, online);
      if (online) {
        this->apply_power_or_cover_state_(state);
      }
    }
    if (window.pending_brightness) {
      const std::string value = window.pending_brightness_value;
      window.pending_brightness = false;
      window.pending_brightness_value.clear();
      this->apply_brightness_(value);
    }
    if (window.pending_color_temperature) {
      const std::string value = window.pending_color_temperature_value;
      window.pending_color_temperature = false;
      window.pending_color_temperature_value.clear();
      this->apply_color_temperature_(value);
    }
    if (window.pending_rgb) {
      const std::string value = window.pending_hs_color_value;
      window.pending_rgb = false;
      window.pending_hs_color_value.clear();
      this->apply_hs_color_(value);
    }
    if (window.pending_supported_color_modes) {
      const std::string value = window.pending_supported_color_modes_value;
      window.pending_supported_color_modes = false;
      window.pending_supported_color_modes_value.clear();
      this->apply_supported_color_modes_(value);
    }
    if (window.pending_min_color_temp_kelvin) {
      const std::string value = window.pending_min_color_temp_kelvin_value;
      window.pending_min_color_temp_kelvin = false;
      window.pending_min_color_temp_kelvin_value.clear();
      this->apply_color_temp_range_(this->parse_int_(value, -1), -1);
    }
    if (window.pending_max_color_temp_kelvin) {
      const std::string value = window.pending_max_color_temp_kelvin_value;
      window.pending_max_color_temp_kelvin = false;
      window.pending_max_color_temp_kelvin_value.clear();
      this->apply_color_temp_range_(-1, this->parse_int_(value, -1));
    }
    if (window.pending_min_mireds) {
      const std::string value = window.pending_min_mireds_value;
      window.pending_min_mireds = false;
      window.pending_min_mireds_value.clear();
      this->apply_color_temp_range_(-1, this->kelvin_from_mired_(value));
    }
    if (window.pending_max_mireds) {
      const std::string value = window.pending_max_mireds_value;
      window.pending_max_mireds = false;
      window.pending_max_mireds_value.clear();
      this->apply_color_temp_range_(this->kelvin_from_mired_(value), -1);
    }
    window.target_mask = 0;
    window.target_brightness_pct = -1;
    window.target_color_temperature_kelvin = -1;
    window.target_rgb_tick = -1;
  }

 private:
  std::string slot_label_() const { return custom_logic::device_slot_label(this->slot_); }

  size_t ui_slot_() const {
    if (custom_logic::normal_ui_storage == nullptr) {
      return static_cast<size_t>(-1);
    }
    custom_logic::load_device_config_if_needed(this->slot_);
    if (custom_logic::cached_device_entity_id(this->slot_) != this->entity_id_) {
      return static_cast<size_t>(-1);
    }
    return custom_logic::normal_ui_slot_for_device_config_slot(this->slot_);
  }

  bool storage_ready_() const {
    return custom_logic::normal_ui_storage != nullptr && custom_logic::is_configurable_device_slot(this->slot_);
  }

  bool is_light_() const { return has_prefix(this->entity_id_, "light."); }
  bool is_cover_() const { return has_prefix(this->entity_id_, "cover."); }
  bool is_automation_() const { return has_prefix(this->entity_id_, "automation."); }

  int parse_int_(const std::string &value, int fallback) const {
    char *end = nullptr;
    const long parsed = strtol(value.c_str(), &end, 10);
    if (end == value.c_str()) {
      return fallback;
    }
    return static_cast<int>(parsed);
  }

  int kelvin_from_mired_(const std::string &value) const {
    char *end = nullptr;
    const float mired = strtof(value.c_str(), &end);
    if (end == value.c_str() || mired <= 0.0f) {
      return -1;
    }
    return static_cast<int>((1000000.0f / mired) + 0.5f);
  }

  bool defer_nonmatching_light_feedback_(size_t ui_slot, const std::string &field, const std::string &value) {
    if (!normal_light_feedback_window_active(ui_slot)) {
      return false;
    }
    auto &window = normal_light_feedback_windows[ui_slot];
    if (field == "state") {
      const bool matches_target = (window.target_power && value == "on") ||
                                  (!window.target_power && value == "off");
      if (matches_target) {
        window.pending_power = false;
        window.pending_state.clear();
        return false;
      }
      window.pending_power = true;
      window.pending_state = value;
      return true;
    }
    if (field == "brightness") {
      const int brightness_pct = custom_logic::brightness_255_to_percent(this->parse_int_(value, -1));
      if ((window.target_mask & custom_logic::NORMAL_LIGHT_FEEDBACK_BRIGHTNESS) != 0 &&
          brightness_pct == window.target_brightness_pct) {
        window.pending_brightness = false;
        window.pending_brightness_value.clear();
        return false;
      }
      window.pending_brightness = true;
      window.pending_brightness_value = value;
      return true;
    }
    if (field == "color_temp_kelvin") {
      const int kelvin = this->parse_int_(value, -1);
      if ((window.target_mask & custom_logic::NORMAL_LIGHT_FEEDBACK_COLOR_TEMPERATURE) != 0 &&
          kelvin == window.target_color_temperature_kelvin) {
        window.pending_color_temperature = false;
        window.pending_color_temperature_value.clear();
        return false;
      }
      window.pending_color_temperature = true;
      window.pending_color_temperature_value = value;
      return true;
    }
    if (field == "hs_color") {
      JsonDocument doc = custom_logic::make_psram_json_document();
      int rgb_tick = -1;
      if (deserializeJson(doc, onx_light::array_json(value)) == DeserializationError::Ok && doc.is<JsonArray>()) {
        JsonArray hs = doc.as<JsonArray>();
        if (hs.size() >= 2) {
          int hue = static_cast<int>(hs[0].as<float>() + 0.5f);
          if (hue < 0) hue = 0;
          rgb_tick = ((hue % 360 + esphome::onx_storage::RGB_TICK_DEGREES / 2) / esphome::onx_storage::RGB_TICK_DEGREES) % esphome::onx_storage::RGB_TICKS;
        }
      }
      if ((window.target_mask & custom_logic::NORMAL_LIGHT_FEEDBACK_RGB) != 0 &&
          rgb_tick == window.target_rgb_tick) {
        window.pending_rgb = false;
        window.pending_hs_color_value.clear();
        return false;
      }
      window.pending_rgb = true;
      window.pending_hs_color_value = value;
      return true;
    }
    if (field == "supported_color_modes") {
      window.pending_supported_color_modes = true;
      window.pending_supported_color_modes_value = value;
      return true;
    }
    if (field == "min_color_temp_kelvin") {
      window.pending_min_color_temp_kelvin = true;
      window.pending_min_color_temp_kelvin_value = value;
      return true;
    }
    if (field == "max_color_temp_kelvin") {
      window.pending_max_color_temp_kelvin = true;
      window.pending_max_color_temp_kelvin_value = value;
      return true;
    }
    if (field == "min_mireds") {
      window.pending_min_mireds = true;
      window.pending_min_mireds_value = value;
      return true;
    }
    if (field == "max_mireds") {
      window.pending_max_mireds = true;
      window.pending_max_mireds_value = value;
      return true;
    }
    return false;
  }

  void apply_power_or_cover_state_(const std::string &state) {
    if (state.empty() || state == "unknown" || state == "unavailable") {
      return;
    }
    if (this->is_cover_()) {
      const size_t ui_slot = this->ui_slot_();
      if (ui_slot == static_cast<size_t>(-1)) {
        return;
      }
      const uint32_t state_code = custom_logic::curtain_state_code_from_ha_state(state);
      custom_logic::normal_ui_storage->set_normal_ui_device_extra_u32(ui_slot, 2, state_code);
      // ESP_LOGI(TAG, "%s cover state stored: ui_slot=%u entity=%s state=%s state_code=%u",
      //          this->slot_label_().c_str(), static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(),
      //          state.c_str(), static_cast<unsigned>(state_code));
      return;
    }

    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    const bool is_on = state == "on";
    if (this->is_light_()) {
      esphome::onx_storage::NormalLightStatePatch patch{};
      patch.has_power = true;
      patch.is_on = is_on;
      custom_logic::normal_ui_storage->normal_device_slot(ui_slot).update_light(patch);
    } else {
      custom_logic::normal_ui_storage->set_normal_ui_device_state(ui_slot, is_on);
    }
    // ESP_LOGI(TAG, "%s power stored: ui_slot=%u entity=%s state=%s", this->slot_label_().c_str(),
    //          static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), is_on ? "ON" : "OFF");
  }

  void apply_brightness_(const std::string &value) {
    const int brightness_pct = custom_logic::brightness_255_to_percent(this->parse_int_(value, -1));
    if (brightness_pct < 0) {
      return;
    }
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    if (custom_logic::is_normal_light_feedback_suppressed(
            ui_slot, custom_logic::NORMAL_LIGHT_FEEDBACK_BRIGHTNESS)) {
      return;
    }
    esphome::onx_storage::NormalLightStatePatch patch{};
    patch.has_brightness_pct = true;
    patch.brightness_pct = static_cast<uint8_t>(std::clamp(brightness_pct, 0, 100));
    custom_logic::normal_ui_storage->normal_device_slot(ui_slot).update_light(patch);
    // ESP_LOGI(TAG, "%s brightness stored: ui_slot=%u entity=%s brightness_pct=%d", this->slot_label_().c_str(),
    //          static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), brightness_pct);
  }

  void apply_color_temperature_(const std::string &value) {
    int kelvin = this->parse_int_(value, -1);
    if (kelvin < 0) {
      return;
    }
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    if (custom_logic::is_normal_light_feedback_suppressed(
            ui_slot, custom_logic::NORMAL_LIGHT_FEEDBACK_COLOR_TEMPERATURE)) {
      return;
    }
    auto light_state = custom_logic::normal_ui_storage->normal_device_slot(ui_slot).light();
    int min_kelvin = static_cast<int>(light_state.min_color_temperature_kelvin);
    int max_kelvin = static_cast<int>(light_state.max_color_temperature_kelvin);
    if (min_kelvin > 0 && max_kelvin > 0 && min_kelvin > max_kelvin) {
      std::swap(min_kelvin, max_kelvin);
    }
    if (min_kelvin > 0 && max_kelvin > 0) {
      kelvin = std::clamp(kelvin, min_kelvin, max_kelvin);
    }
    esphome::onx_storage::NormalLightStatePatch patch{};
    patch.has_color_temperature_kelvin = true;
    patch.color_temperature_kelvin = static_cast<uint16_t>(std::clamp(kelvin, 0, 65535));
    custom_logic::normal_ui_storage->normal_device_slot(ui_slot).update_light(patch);
    // ESP_LOGI(TAG, "%s color temperature stored: ui_slot=%u entity=%s kelvin=%d", this->slot_label_().c_str(),
    //          static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), kelvin);
  }

  void apply_hs_color_(const std::string &value) {
    JsonDocument doc = custom_logic::make_psram_json_document();
    if (deserializeJson(doc, onx_light::array_json(value)) != DeserializationError::Ok || !doc.is<JsonArray>()) {
      return;
    }
    JsonArray hs = doc.as<JsonArray>();
    if (hs.size() < 2) {
      return;
    }
    if(!hs[0].is<float>() || !hs[1].is<float>() || !std::isfinite(hs[0].as<float>()) || !std::isfinite(hs[1].as<float>()))return;
    int hue = static_cast<int>(hs[0].as<float>() + 0.5f);
    int saturation = static_cast<int>(hs[1].as<float>() + 0.5f);
    if (hue < 0) {
      hue = 0;
    }
    if (hue >= 360) {
      hue %= 360;
    }
    saturation = std::clamp(saturation, 0, 100);
    const int rgb_tick = ((hue + esphome::onx_storage::RGB_TICK_DEGREES / 2) / esphome::onx_storage::RGB_TICK_DEGREES) % esphome::onx_storage::RGB_TICKS;
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    if (custom_logic::is_normal_light_feedback_suppressed(
            ui_slot, custom_logic::NORMAL_LIGHT_FEEDBACK_RGB)) {
      return;
    }
    auto &detail=entity_details[this->slot_];
    if(detail.entity_id!=this->entity_id_) {detail=EntityDetailState{};detail.entity_id=this->entity_id_;}
    detail.light_hue=hs[0].as<float>();detail.light_saturation=hs[1].as<float>();
    esphome::onx_storage::NormalLightStatePatch patch{};
    patch.has_rgb_tick = true;
    patch.rgb_tick = static_cast<uint8_t>(rgb_tick);
    custom_logic::normal_ui_storage->normal_device_slot(ui_slot).update_light(patch);
    // ESP_LOGI(TAG, "%s hs color stored: ui_slot=%u entity=%s hue=%d saturation=%d rgb_tick=%d",
    //          this->slot_label_().c_str(), static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), hue,
    //          saturation, rgb_tick);
  }

  void apply_cover_position_(const std::string &value) {
    const int position = std::clamp(this->parse_int_(value, -1), 0, 100);
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    custom_logic::normal_ui_storage->set_normal_ui_device_position(ui_slot, static_cast<uint8_t>(position));
    custom_logic::normal_ui_storage->set_normal_ui_device_extra_u32(ui_slot, 1, static_cast<uint32_t>(position));
    // ESP_LOGI(TAG, "%s cover position stored: ui_slot=%u entity=%s position=%d", this->slot_label_().c_str(),
    //          static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), position);
  }

  void apply_automation_last_triggered_(const std::string &value) {
    if (!this->is_automation_()) {
      return;
    }
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1) || ui_slot >= automation_last_triggered_values().size()) {
      return;
    }
    automation_last_triggered_entity_ids()[ui_slot] = this->entity_id_;
    automation_last_triggered_values()[ui_slot] = value;
    ESP_LOGI(TAG, "%s automation last_triggered updated: ui_slot=%u entity=%s value=%s",
             this->slot_label_().c_str(), static_cast<unsigned>(ui_slot + 1),
             this->entity_id_.c_str(), value.c_str());
  }

  void apply_supported_color_modes_(const std::string &value) {
    JsonDocument doc = custom_logic::make_psram_json_document();
    const auto modes=onx_control::options(value);
    if(modes.empty())return;
    auto array=doc.to<JsonArray>();
    for(const auto &mode:modes)array.add(mode);
    uint32_t mask = custom_logic::infer_light_capability_mask(doc.as<JsonArrayConst>());
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    esphome::onx_storage::NormalLightStatePatch patch{};
    patch.has_capability_mask = true;
    patch.capability_mask = mask;
    custom_logic::normal_ui_storage->normal_device_slot(ui_slot).update_light(patch);
    // ESP_LOGI(TAG, "%s light capability stored: ui_slot=%u entity=%s mask=%u", this->slot_label_().c_str(),
    //          static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), static_cast<unsigned>(mask));
  }

  void apply_color_temp_range_(int min_kelvin, int max_kelvin) {
    if (!this->is_light_()) {
      return;
    }
    const size_t ui_slot = this->ui_slot_();
    if (ui_slot == static_cast<size_t>(-1)) {
      return;
    }
    if (min_kelvin < 0) {
      min_kelvin =
          static_cast<int>(custom_logic::normal_ui_storage->normal_device_slot(ui_slot).light().min_color_temperature_kelvin);
    }
    if (max_kelvin < 0) {
      max_kelvin =
          static_cast<int>(custom_logic::normal_ui_storage->normal_device_slot(ui_slot).light().max_color_temperature_kelvin);
    }
    uint16_t normalized_min = 0;
    uint16_t normalized_max = 0;
    custom_logic::normalize_kelvin_range_for_storage(min_kelvin, max_kelvin, &normalized_min, &normalized_max);
    esphome::onx_storage::NormalLightStatePatch patch{};
    patch.has_color_temperature_range = true;
    patch.min_color_temperature_kelvin = normalized_min;
    patch.max_color_temperature_kelvin = normalized_max;
    custom_logic::normal_ui_storage->normal_device_slot(ui_slot).update_light(patch);
    // ESP_LOGI(TAG, "%s color temp range stored: ui_slot=%u entity=%s min=%u max=%u", this->slot_label_().c_str(),
    //          static_cast<unsigned>(ui_slot + 1), this->entity_id_.c_str(), static_cast<unsigned>(normalized_min),
    //          static_cast<unsigned>(normalized_max));
  }

  size_t slot_;
  std::string entity_id_;
};

inline void set_companion_timers(esphome::api::APIServer *api, const std::string &csv) {
  std::vector<std::string> next;
  size_t pos = 0;
  while (pos < csv.size() && next.size() < COMPANION_TIMER_SLOTS) {
    size_t comma = csv.find(',', pos);
    std::string item = csv.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
    if (item.size() > 7 && item.size() <= 128 && has_prefix(item, "sensor.") &&
        std::find(next.begin(), next.end(), item) == next.end()) {
      bool ok = true;
      for (size_t k = 7; k < item.size(); ++k) {
        const char c = item[k];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) { ok = false; break; }
      }
      if (ok) next.push_back(std::move(item));
    }
    if (comma == std::string::npos) break;
    pos = comma + 1;
  }
  bool same = true;
  for (size_t i = 0; i < COMPANION_TIMER_SLOTS; ++i) {
    const std::string want = i < next.size() ? next[i] : std::string();
    if (companion_timers[i].entity_id != want) { same = false; break; }
  }
  if (same) return;
  for (size_t i = 0; i < COMPANION_TIMER_SLOTS; ++i) {
    onx_subs::registry.release(onx_subs::owner(onx_subs::Kind::ASSIST, 8 + i));
    companion_timers[i] = EntityDetailState{};
  }
  if (api == nullptr) return;
  for (size_t i = 0; i < next.size(); ++i) {
    companion_timers[i].entity_id = next[i];
    onx_subs::registry.acquire(api, onx_subs::owner(onx_subs::Kind::ASSIST, 8 + i), next[i], "timers",
                               [i](esphome::StringRef raw) {
      DeviceSlotStateUpdater::apply_timers_attribute(companion_timers[i], raw.str());
    });
  }
}

// Source sensors of the integration's "Timer feeds" option (set_timer_sources),
// listed in the configuration page's Timers section. Changing them goes through
// room_companion.set_timer_feeds; the integration then pushes both lists again.
static constexpr size_t COMPANION_TIMER_SOURCES = 8;
inline std::vector<std::string> companion_timer_sources;
inline bool companion_timer_sources_known = false;  // The integration sent them.
inline std::string companion_timer_feeds_error;     // Last failed change, for the page.
inline bool valid_sensor_entity(const std::string &item) {
  if (item.size() <= 7 || item.size() > 128 || !has_prefix(item, "sensor.")) return false;
  for (size_t k = 7; k < item.size(); ++k) {
    const char c = item[k];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}
inline void set_companion_timer_sources(const std::string &csv) {
  std::vector<std::string> next;
  size_t pos = 0;
  while (pos < csv.size() && next.size() < COMPANION_TIMER_SOURCES) {
    size_t comma = csv.find(',', pos);
    std::string item = csv.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
    if (valid_sensor_entity(item) && std::find(next.begin(), next.end(), item) == next.end()) next.push_back(std::move(item));
    if (comma == std::string::npos) break;
    pos = comma + 1;
  }
  companion_timer_sources = std::move(next);
  companion_timer_sources_known = true;
  companion_timer_feeds_error.clear();
}

inline void flush_normal_light_feedback_window(size_t ui_slot, const std::string &entity_id) {
  if (ui_slot >= normal_light_feedback_windows.size() || normal_light_feedback_window_active(ui_slot)) {
    return;
  }
  DeviceSlotStateUpdater(ui_slot, entity_id).flush_deferred_light_feedback();
}

inline void subscribe_field(esphome::api::APIServer *api_server, size_t slot, const std::string &entity_id,
                            const std::string &field, const std::string &attribute) {
#ifdef USE_API_HOMEASSISTANT_STATES
  if (api_server == nullptr) {
    ESP_LOGW(TAG, "%s api server is null, skip HA entity subscription", custom_logic::device_slot_label(slot).c_str());
    return;
  }
  if (!is_valid_entity_id(entity_id)) {
    ESP_LOGI(TAG, "%s has no valid HA entity subscription", custom_logic::device_slot_label(slot).c_str());
    return;
  }
  if (slot >= custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT) return;
  onx_subs::registry.acquire(api_server, onx_subs::owner(onx_subs::Kind::PRIMARY, slot), entity_id, attribute,
      [slot, entity_id, field](esphome::StringRef value) {
        DeviceSlotStateUpdater(slot, entity_id).on_state_changed(field, value);
      });
#else
  ESP_LOGW(TAG, "%s entity=%s field=%s skipped; api.homeassistant_states is disabled",
           custom_logic::device_slot_label(slot).c_str(), entity_id.c_str(), field.c_str());
#endif
}

inline void subscribe_secondary(esphome::api::APIServer *api_server,size_t slot,const std::string &primary) {
#ifdef USE_API_HOMEASSISTANT_STATES
  if(slot>=custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT)return;
  const auto who=onx_subs::owner(onx_subs::Kind::SECONDARY,slot);
  const auto &config=onx_sensor_view::configs[slot];
  if(!api_server || primary.empty() || primary!=config.primary || !config.secondary[0]) {onx_subs::registry.release(who);return;}
  const std::string secondary=config.secondary;
  onx_subs::registry.release(who,&secondary);
  for(const std::string attribute : {std::string(""),std::string("unit_of_measurement")}) {
    onx_subs::registry.acquire(api_server,who,secondary,attribute,
      [slot,primary,secondary,attribute](esphome::StringRef raw) {
        const auto &c=onx_sensor_view::configs[slot];
        if(primary!=c.primary || secondary!=c.secondary || custom_logic::cached_device_entity_id(slot)!=primary)return;
        auto &state=onx_sensor_view::states[slot];state.bind(c);
        const std::string value=raw.str();
        if(!attribute.empty()) {state.unit=value;return;}
        state.received=true;state.available=value!="unknown"&&value!="unavailable"&&value!="None"&&!value.empty();
        state.value=value.substr(0,192);state.secondary_epoch=0;
        if(state.available) parse_ha_datetime_epoch(value.size()==10?value+"T00:00:00":value,&state.secondary_epoch);
      });
  }
#endif
}
inline void sample_sensor_history(time_t now) {
  for(size_t i=0;i<onx_sensor_view::configs.allocated_limit();++i) {
    const auto *cp=onx_sensor_view::configs.find(i);
    if(!cp || !cp->graph || custom_logic::cached_device_entity_id(i)!=cp->primary)continue;
    const auto &c=*cp;
    auto &s=onx_sensor_view::states[i];s.bind(c);
    if(std::string(c.primary).rfind("switch.",0)==0) {
      if(s.received && s.available && (s.unit=="W" || s.unit=="kWh"))s.sample(now,detail_number(s.value));
    } else {
      const auto *d=entity_detail(c.primary);
      if(d&&d->received&&d->available)s.sample(now,detail_number(d->state));
    }
  }
}

inline void subscribe_gesture_feedback(esphome::api::APIServer *api,size_t slot,const std::string &primary) {
#ifdef USE_API_HOMEASSISTANT_STATES
  if(slot>=custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT)return;
  const auto who=onx_subs::owner(onx_subs::Kind::GESTURE,slot);
  const auto &config=onx_gesture::configs[slot];
  bool enabled=!primary.empty() && primary==config.entity && (config.events || config.responses || config.feedback[0]);
  for(const auto &action:config.actions)enabled=enabled || (primary==config.entity && action[0] && std::strcmp(action,"none")!=0);
  if(!api || primary.empty() || primary!=config.entity || !enabled) {onx_subs::registry.release(who);return;}
  const std::string entity=config.feedback[0]?config.feedback:primary;
  if(!onx_subs::registry.owns(who,entity))onx_gesture::states[slot]=onx_gesture::State{};
  onx_subs::registry.release(who,&entity);
  bool existing=true;
  for(const std::string attribute:{std::string(""),std::string("unit_of_measurement")}) {
    const auto result=onx_subs::registry.acquire(api,who,entity,attribute,
        [slot,primary,entity,attribute](esphome::StringRef raw) {
          const std::string value=raw.str();
          const auto &current=onx_gesture::configs[slot];
          if(custom_logic::cached_device_entity_id(slot)!=primary || primary!=current.entity ||
              entity!=(current.feedback[0]?std::string(current.feedback):primary))return;
          auto &state=onx_gesture::states[slot];
          if(attribute.empty())onx_gesture::feedback(slot,value,state.unit,millis());
          else state.unit=onx_notification::clipped(value,24);
        });
    existing=existing && result==onx_subs::Result::EXISTING;
  }
  if(existing && !onx_gesture::states[slot].received)
    for(const std::string attribute:{std::string(""),std::string("unit_of_measurement")})
      onx_subs::registry.refresh(entity,attribute);
#endif
}

// Frees per-slot runtime caches when a slot stops showing an entity, so removed
// controls release their strings, history and feedback state without a reboot.
inline void release_slot_runtime(size_t slot,const std::string &entity_id) {
  if(slot>=custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT)return;
  auto &detail=entity_details[slot];
  if(detail.entity_id!=entity_id) detail=EntityDetailState{};
  if(onx_icon_state::metadata[slot].entity!=entity_id) onx_icon_state::metadata[slot].bind(entity_id);
  if(slot<onx_sensor_view::states.size() && onx_sensor_view::configs[slot].primary!=entity_id)
    onx_sensor_view::states[slot]=onx_sensor_view::State{};
}

// Releases every Home Assistant subscription a slot holds (primary entity,
// secondary sensor and gesture feedback) along with its runtime caches.
inline void release_slot(size_t slot) {
  if(slot>=custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT)return;
  for(auto kind:{onx_subs::Kind::PRIMARY,onx_subs::Kind::SECONDARY,onx_subs::Kind::GESTURE})
    onx_subs::registry.release(onx_subs::owner(kind,slot));
  if(slot<custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT) onx_gesture::states[slot]=onx_gesture::State{};
  release_slot_runtime(slot,"");
}

inline void subscribe_entity(esphome::api::APIServer *api_server, size_t slot, const std::string &entity_id) {
  if (!is_valid_entity_id(entity_id)) {
    release_slot(slot);
    ESP_LOGI(TAG, "%s has no valid dynamic HA entity subscription", custom_logic::device_slot_label(slot).c_str());
    return;
  }
  // Keep listeners that already follow this entity; release anything else the
  // slot followed before so its memory can be reclaimed.
  onx_subs::registry.release(onx_subs::owner(onx_subs::Kind::PRIMARY, slot), &entity_id);
  release_slot_runtime(slot, entity_id);

  subscribe_gesture_feedback(api_server,slot,entity_id);
  subscribe_secondary(api_server,slot,entity_id);
  subscribe_field(api_server, slot, entity_id, "state", "");
  subscribe_field(api_server, slot, entity_id, "icon", "icon");
  subscribe_field(api_server, slot, entity_id, "device_class", "device_class");

  if (has_prefix(entity_id, "sensor.") || has_prefix(entity_id, "binary_sensor.")) {
    subscribe_field(api_server, slot, entity_id, "unit_of_measurement", "unit_of_measurement");
    if (has_prefix(entity_id, "sensor.")) subscribe_field(api_server, slot, entity_id, "timers", "timers");
  } else if (has_prefix(entity_id, "timer.")) {
    for (const char *attribute : {"duration", "remaining", "finishes_at"})
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "weather.")) {
    for (const char *attribute : weather_attributes())
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "media_player.")) {
    for (const char *attribute : {"media_content_id", "media_duration", "media_position", "media_position_updated_at", "volume_level", "media_title", "media_artist", "entity_picture", "supported_features", "source_list", "source", "is_volume_muted"})
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "climate.")) {
    for (const char *attribute : {"current_temperature", "temperature", "target_temp_low", "target_temp_high",
                                  "hvac_modes", "min_temp", "max_temp", "target_temp_step", "supported_features",
                                  "preset_modes", "preset_mode", "fan_modes", "fan_mode", "swing_modes", "swing_mode", "swing_horizontal_modes", "swing_horizontal_mode",
                                  "humidity", "min_humidity", "max_humidity"})
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "fan.")) {
    for (const char *attribute : {"supported_features", "percentage", "percentage_step", "preset_modes", "preset_mode", "oscillating", "direction"})
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "number.") || has_prefix(entity_id, "input_number.")) {
    for (const char *attribute : {"min", "max", "step", "unit_of_measurement"})
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "select.") || has_prefix(entity_id, "input_select.")) {
    subscribe_field(api_server, slot, entity_id, "options", "options");
  } else if (has_prefix(entity_id, "event.")) {
    subscribe_field(api_server, slot, entity_id, "event_type", "event_type");
  } else if (has_prefix(entity_id, "siren.")) {
    for (const char *attribute : {"supported_features", "available_tones"})
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
  } else if (has_prefix(entity_id, "light.")) {
    for (const char *attribute : light_attributes()) {
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
    }
  } else if (has_prefix(entity_id, "cover.")) {
    for (const char *attribute : cover_attributes()) {
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
    }
  } else if (has_prefix(entity_id, "automation.")) {
    for (const char *attribute : automation_attributes()) {
      subscribe_field(api_server, slot, entity_id, attribute, attribute);
    }
  }

  ESP_LOGI(TAG, "%s subscribed HA entity: %s", custom_logic::device_slot_label(slot).c_str(), entity_id.c_str());
}

// Main-loop subscription housekeeping: registers deferred pairs, announces new
// pairs to a live HA session and reclaims rows no slot uses any more.
inline void tick_subscriptions(esphome::api::APIServer *api) {
  if (onx_subs::registry.tick(api, millis())) {
    ESP_LOGI(TAG, "Released HA subscriptions are still forwarded; refreshing the HA connection");
    custom_logic::disconnect_all_clients_for_refresh(api);
  }
}

// Recovery reads use existing callbacks and one-shot Native API requests. They do not
// add subscriptions, reconnect Wi-Fi, replay actions, or grow the subscription table.
inline onx_memory::PagedArray<onx_recovery::Retry, custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT> recovery_policy{};
inline std::vector<std::string> recovery_queue;
inline std::string recovering_entity;
inline size_t recovery_cursor{0};
inline uint32_t recovery_started_ms{0}, recovery_manual_ms{0};
inline bool recovery_manual_once{false};
inline bool queue_entity_refresh(const std::string &entity, bool manual) {
  const uint32_t now = millis();
  if (!is_valid_entity_id(entity)) return false;
  if (manual && recovery_manual_once && now - recovery_manual_ms < 2000) return false;
  if (recovering_entity == entity || std::find(recovery_queue.begin(), recovery_queue.end(), entity) != recovery_queue.end()) return false;
  if (recovery_queue.size() >= 21) return false;
  if (manual) { recovery_manual_ms = now; recovery_manual_once = true; cancel_controls(); }
  recovery_queue.push_back(entity);
  return true;
}
inline void recover_entity_states(esphome::api::APIServer *api, bool connected) {
#ifdef USE_API_HOMEASSISTANT_STATES
  const uint32_t now = millis();
  static onx_memory::PagedArray<onx_recovery::Retry, custom_logic::CONFIGURABLE_DEVICE_SLOT_COUNT> secondary_recovery{};
  if (!api || !connected) {
    recovery_queue.clear(); recovering_entity.clear(); recovery_cursor = 0;
    const size_t limit = recovery_policy.allocated_limit();
    for (size_t i = 0; i < limit; ++i) {
      if (auto *retry = recovery_policy.find(i)) { retry->since = now; retry->delay = 10000; }
    }
    return;
  }
  const size_t active_slots = custom_logic::active_slot_limit();
  for (size_t slot = 0; slot < active_slots; ++slot) {
    const auto entity = custom_logic::cached_device_entity_id(slot);
    const auto *detail = entity_detail(entity);
    const bool ready = detail != nullptr && detail->received && detail->available;
    if (is_valid_entity_id(entity) && recovery_policy[slot].due(entity, ready, now)) {
      queue_entity_refresh(entity, false);
      recovery_policy[slot].attempted(now);
    }
  }
  for(size_t i=0;i<onx_sensor_view::configs.allocated_limit();++i) {
    const auto *cp=onx_sensor_view::configs.find(i);
    if(!cp)continue;
    const auto &c=*cp;const auto &s=onx_sensor_view::states[i];
    if(custom_logic::cached_device_entity_id(i)!=c.primary)continue;
    if(secondary_recovery[i].due(c.secondary,s.received&&s.available,now)) {
      queue_entity_refresh(c.secondary,false);secondary_recovery[i].attempted(now);
    }
  }
  if (recovering_entity.empty()) {
    if (recovery_queue.empty()) return;
    recovering_entity = std::move(recovery_queue.front()); recovery_queue.erase(recovery_queue.begin());
    recovery_cursor = 0; recovery_started_ms = now;
  }
  bool still_selected = custom_logic::cached_standby_weather_entity_id == recovering_entity;
  for (size_t slot = 0; slot < active_slots; ++slot) {
    const auto *sc = onx_sensor_view::configs.find(slot);
    still_selected |= custom_logic::cached_device_entity_id(slot) == recovering_entity ||
        (sc != nullptr && custom_logic::cached_device_entity_id(slot)==sc->primary && recovering_entity==sc->secondary);
  }
  if (!still_selected || now - recovery_started_ms > 15000) { recovering_entity.clear(); return; }
  while (const auto *record = api->get_state_sub(recovery_cursor)) {
    const auto &sub = *record;
    if (sub.entity_id == nullptr || recovering_entity != sub.entity_id) { ++recovery_cursor; continue; }
    esphome::api::SubscribeHomeAssistantStateResponse request;
    request.entity_id = esphome::StringRef(sub.entity_id);
    request.attribute = esphome::StringRef(sub.attribute == nullptr ? "" : sub.attribute);
    request.once = true;
    bool sent = false;
    for (const auto &client : api->active_clients())
      if (client != nullptr && client->is_authenticated()) sent |= client->send_message(request);
    if (sent) ++recovery_cursor;
    return; // At most one field per 100ms; retry the cursor on transport backpressure.
  }
  recovering_entity.clear();
#endif
}

inline void subscribe_standby_weather_field(esphome::api::APIServer *api_server, const std::string &entity_id,
                                            const std::string &field, const std::string &attribute,
                                            std::string *entity_id_out, std::string *state_out,
                                            std::string *temperature_out, std::string *temperature_unit_out,
                                            std::string *humidity_out) {
#ifdef USE_API_HOMEASSISTANT_STATES
  if (api_server == nullptr) {
    ESP_LOGW(TAG, "api server is null, skip standby weather HA subscription");
    return;
  }
  if (!is_valid_entity_id(entity_id) || !has_prefix(entity_id, "weather.")) {
    ESP_LOGI(TAG, "standby weather has no valid HA entity subscription");
    return;
  }
  onx_subs::registry.acquire(api_server, onx_subs::owner(onx_subs::Kind::WEATHER, 0), entity_id, attribute,
      [entity_id, field, entity_id_out, state_out, temperature_out, temperature_unit_out, humidity_out](
          esphome::StringRef raw_value) {
        const std::string value = raw_value.str();
        // ESP_LOGI(TAG, "standby_weather entity=%s field=%s value=%s", entity_id.c_str(), field.c_str(), value.c_str());
        if (entity_id_out != nullptr) {
          *entity_id_out = entity_id;
        }
        if (field == "state" && state_out != nullptr) {
          *state_out = value;
        } else if (field == "temperature" && temperature_out != nullptr) {
          *temperature_out = value.empty() ? "unknown" : value;
        } else if (field == "temperature_unit" && temperature_unit_out != nullptr) {
          *temperature_unit_out = value;
        } else if (field == "humidity" && humidity_out != nullptr) {
          *humidity_out = value.empty() ? "unknown" : value;
        }
      });
#else
  ESP_LOGW(TAG, "standby weather entity=%s field=%s skipped; api.homeassistant_states is disabled",
           entity_id.c_str(), field.c_str());
#endif
}

inline void subscribe_standby_weather_entity(esphome::api::APIServer *api_server, const std::string &entity_id,
                                             std::string *entity_id_out, std::string *state_out,
                                             std::string *temperature_out, std::string *temperature_unit_out,
                                             std::string *humidity_out) {
  const auto who = onx_subs::owner(onx_subs::Kind::WEATHER, 0);
  if (!is_valid_entity_id(entity_id) || !has_prefix(entity_id, "weather.")) {
    onx_subs::registry.release(who);
    ESP_LOGI(TAG, "standby weather has no valid dynamic HA entity subscription");
    return;
  }
  onx_subs::registry.release(who, &entity_id);

  subscribe_standby_weather_field(api_server, entity_id, "state", "", entity_id_out, state_out, temperature_out,
                                  temperature_unit_out, humidity_out);
  for (const char *attribute : {"temperature", "temperature_unit", "humidity"}) {
    subscribe_standby_weather_field(api_server, entity_id, attribute, attribute, entity_id_out, state_out,
                                    temperature_out, temperature_unit_out, humidity_out);
  }
  ESP_LOGI(TAG, "standby weather subscribed HA entity: %s", entity_id.c_str());
}

inline void subscribe_standby_weather_config_entity_from_select(esphome::select::Select *standby_weather_select,
                                                                esphome::api::APIServer *api_server,
                                                                std::string *entity_id_out,
                                                                std::string *state_out,
                                                                std::string *temperature_out,
                                                                std::string *temperature_unit_out,
                                                                std::string *humidity_out) {
  subscribe_standby_weather_entity(api_server, entity_id_from_select(standby_weather_select), entity_id_out, state_out,
                                   temperature_out, temperature_unit_out, humidity_out);
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::api::APIServer *api_server) {
  subscribe_entity(api_server, 0, entity_id_from_select(device1_select));
  subscribe_entity(api_server, 1, entity_id_from_select(device2_select));
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::select::Select *device3_select,
                                                          esphome::select::Select *device4_select,
                                                          esphome::select::Select *device5_select,
                                                          esphome::select::Select *device6_select,
                                                          esphome::select::Select *device7_select,
                                                          esphome::select::Select *device8_select,
                                                          esphome::select::Select *device9_select,
                                                          esphome::select::Select *device10_select,
                                                          esphome::api::APIServer *api_server) {
  subscribe_entity(api_server, 0, entity_id_from_select(device1_select));
  subscribe_entity(api_server, 1, entity_id_from_select(device2_select));
  subscribe_entity(api_server, 2, entity_id_from_select(device3_select));
  subscribe_entity(api_server, 3, entity_id_from_select(device4_select));
  subscribe_entity(api_server, 4, entity_id_from_select(device5_select));
  subscribe_entity(api_server, 5, entity_id_from_select(device6_select));
  subscribe_entity(api_server, 6, entity_id_from_select(device7_select));
  subscribe_entity(api_server, 7, entity_id_from_select(device8_select));
  subscribe_entity(api_server, 8, entity_id_from_select(device9_select));
  subscribe_entity(api_server, 9, entity_id_from_select(device10_select));
  for(size_t slot=10;slot<custom_logic::active_slot_limit();++slot) {
    custom_logic::load_device_config_if_needed(slot);
    subscribe_entity(api_server,slot,custom_logic::cached_device_entity_id(slot));
  }
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::select::Select *standby_weather_select,
                                                          esphome::api::APIServer *api_server,
                                                          std::string *weather_entity_id_out,
                                                          std::string *weather_state_out,
                                                          std::string *weather_temperature_out,
                                                          std::string *weather_temperature_unit_out,
                                                          std::string *weather_humidity_out) {
  subscribe_device_config_entities_from_selects(device1_select, device2_select, api_server);
  subscribe_standby_weather_config_entity_from_select(standby_weather_select, api_server, weather_entity_id_out,
                                                      weather_state_out, weather_temperature_out,
                                                      weather_temperature_unit_out, weather_humidity_out);
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::select::Select *device3_select,
                                                          esphome::select::Select *device4_select,
                                                          esphome::select::Select *device5_select,
                                                          esphome::select::Select *device6_select,
                                                          esphome::select::Select *device7_select,
                                                          esphome::select::Select *device8_select,
                                                          esphome::select::Select *device9_select,
                                                          esphome::select::Select *device10_select,
                                                          esphome::select::Select *standby_weather_select,
                                                          esphome::api::APIServer *api_server,
                                                          std::string *weather_entity_id_out,
                                                          std::string *weather_state_out,
                                                          std::string *weather_temperature_out,
                                                          std::string *weather_temperature_unit_out,
                                                          std::string *weather_humidity_out) {
  subscribe_device_config_entities_from_selects(device1_select, device2_select, device3_select, device4_select,
                                                device5_select, device6_select, device7_select, device8_select,
                                                device9_select, device10_select, api_server);
  subscribe_standby_weather_config_entity_from_select(standby_weather_select, api_server, weather_entity_id_out,
                                                      weather_state_out, weather_temperature_out,
                                                      weather_temperature_unit_out, weather_humidity_out);
}

}  // namespace custom_logic_entity_sub

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::api::APIServer *api_server) {
  custom_logic_entity_sub::subscribe_device_config_entities_from_selects(device1_select, device2_select, api_server);
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::select::Select *device3_select,
                                                          esphome::select::Select *device4_select,
                                                          esphome::select::Select *device5_select,
                                                          esphome::select::Select *device6_select,
                                                          esphome::select::Select *device7_select,
                                                          esphome::select::Select *device8_select,
                                                          esphome::select::Select *device9_select,
                                                          esphome::select::Select *device10_select,
                                                          esphome::api::APIServer *api_server) {
  custom_logic_entity_sub::subscribe_device_config_entities_from_selects(device1_select, device2_select, device3_select,
                                                                         device4_select, device5_select, device6_select,
                                                                         device7_select, device8_select, device9_select,
                                                                         device10_select, api_server);
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::select::Select *standby_weather_select,
                                                          esphome::api::APIServer *api_server,
                                                          std::string *weather_entity_id_out,
                                                          std::string *weather_state_out,
                                                          std::string *weather_temperature_out,
                                                          std::string *weather_temperature_unit_out,
                                                          std::string *weather_humidity_out) {
  custom_logic_entity_sub::subscribe_device_config_entities_from_selects(
      device1_select, device2_select, standby_weather_select, api_server, weather_entity_id_out, weather_state_out,
      weather_temperature_out, weather_temperature_unit_out, weather_humidity_out);
}

inline void subscribe_device_config_entities_from_selects(esphome::select::Select *device1_select,
                                                          esphome::select::Select *device2_select,
                                                          esphome::select::Select *device3_select,
                                                          esphome::select::Select *device4_select,
                                                          esphome::select::Select *device5_select,
                                                          esphome::select::Select *device6_select,
                                                          esphome::select::Select *device7_select,
                                                          esphome::select::Select *device8_select,
                                                          esphome::select::Select *device9_select,
                                                          esphome::select::Select *device10_select,
                                                          esphome::select::Select *standby_weather_select,
                                                          esphome::api::APIServer *api_server,
                                                          std::string *weather_entity_id_out,
                                                          std::string *weather_state_out,
                                                          std::string *weather_temperature_out,
                                                          std::string *weather_temperature_unit_out,
                                                          std::string *weather_humidity_out) {
  custom_logic_entity_sub::subscribe_device_config_entities_from_selects(
      device1_select, device2_select, device3_select, device4_select, device5_select, device6_select, device7_select,
      device8_select, device9_select, device10_select, standby_weather_select, api_server, weather_entity_id_out,
      weather_state_out, weather_temperature_out, weather_temperature_unit_out, weather_humidity_out);
}
