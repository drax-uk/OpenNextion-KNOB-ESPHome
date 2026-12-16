// Reference-counted HA subscriptions: shared rows, release, deferred compaction,
// live-session announcements and re-entrant dispatch, against a model of the
// ESPHome 2026.12 APIServer subscription table.
#define ONX_SUBSCRIPTIONS_TEST
#define USE_API_HOMEASSISTANT_STATES
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace esphome {
struct StringRef {
  std::string value;
  StringRef() = default;
  explicit StringRef(const char *s) : value(s) {}
  explicit StringRef(const std::string &s) : value(s) {}
  std::string str() const { return value; }
};
template<typename T> using optional = std::optional<T>;
namespace api {
struct SubscribeHomeAssistantStateResponse {
  StringRef entity_id, attribute;
  bool once{false};
};
struct Client {
  std::vector<SubscribeHomeAssistantStateResponse> sent;
  size_t room{1000};
  bool is_authenticated() const { return true; }
  bool send_message(const SubscribeHomeAssistantStateResponse &message) {
    if (room == 0) return false;
    --room;
    sent.push_back(message);
    return true;
  }
};
struct APIServer {
  struct HomeAssistantStateSubscription {
    const char *entity_id;
    const char *attribute;
    std::function<void(StringRef)> callback;
    bool once;
    uint16_t entity_id_len;
  };
  std::vector<HomeAssistantStateSubscription> state_subs_;
  std::vector<std::unique_ptr<Client>> clients;
  bool subscribed{false};
  // entity_id and attribute must outlive the server, as in ESPHome.
  void subscribe_home_assistant_state(const char *entity_id, const char *attribute, std::function<void(StringRef)> f) {
    state_subs_.push_back({entity_id, attribute, std::move(f), false, static_cast<uint16_t>(std::string(entity_id).size())});
  }
  const HomeAssistantStateSubscription *get_state_sub(size_t index) const {
    return index < state_subs_.size() ? &state_subs_[index] : nullptr;
  }
  const std::vector<std::unique_ptr<Client>> &active_clients() const { return clients; }
  bool is_connected_with_state_subscription() const { return subscribed; }
  // Mirrors APIConnection::on_home_assistant_state_response.
  void deliver(const std::string &entity, const std::string &attribute, const std::string &state) {
    for (auto &it : state_subs_) {
      if (entity.size() != it.entity_id_len || entity != it.entity_id) continue;
      if (it.attribute != nullptr ? attribute != it.attribute : !attribute.empty()) continue;
      it.callback(StringRef(state));
    }
  }
};
}  // namespace api
}  // namespace esphome

#include "../onx_subscriptions.h"

using onx_subs::Kind;
using onx_subs::owner;
using onx_subs::Registry;
using onx_subs::Result;

// Rows HA tracks for an entity; parked rows only ask for a value once.
static size_t rows_for(const esphome::api::APIServer &api, const std::string &entity) {
  size_t count = 0;
  for (const auto &row : api.state_subs_)
    if (!row.once && entity == row.entity_id) ++count;
  return count;
}

int main() {
  // Shared pairs, fan-out and release without HA connected.
  {
    esphome::api::APIServer api;
    Registry reg;
    std::string a, b;
    const auto s0 = owner(Kind::PRIMARY, 0), s1 = owner(Kind::PRIMARY, 1);
    assert(reg.acquire(&api, s0, "light.desk", "", [&](esphome::StringRef v) { a = v.str(); }) == Result::ADDED);
    assert(reg.acquire(&api, s0, "light.desk", "", [&](esphome::StringRef) { a = "dup"; }) == Result::EXISTING);
    assert(reg.acquire(&api, s1, "light.desk", "", [&](esphome::StringRef v) { b = v.str(); }) == Result::ADDED);
    assert(rows_for(api, "light.desk") == 1);
    api.deliver("light.desk", "", "on");
    assert(a == "on" && b == "on");

    // Another component's row must survive compaction.
    api.subscribe_home_assistant_state("sun.sun", nullptr, [](esphome::StringRef) {});

    reg.release(s0);
    api.deliver("light.desk", "", "off");
    assert(a == "on" && b == "off");
    reg.release(s1);
    reg.tick(&api, 1000);
    assert(rows_for(api, "light.desk") == 1);  // Debounced.
    // Revived before compaction: same row, no new subscription.
    assert(reg.acquire(&api, s1, "light.desk", "", [&](esphome::StringRef v) { b = "revived:" + v.str(); }) == Result::ADDED);
    assert(rows_for(api, "light.desk") == 1);
    api.deliver("light.desk", "", "on");
    assert(b == "revived:on");
    reg.release(s1);
    reg.tick(&api, 2000);
    reg.tick(&api, 5500);
    assert(rows_for(api, "light.desk") == 0);
    assert(rows_for(api, "sun.sun") == 1);
    assert(reg.entry_count() == 0);
    api.deliver("light.desk", "", "on");  // No listener, no crash.
    assert(b == "revived:off" || b == "revived:on");

    // The parked row serves the next pair; the table does not grow.
    assert(api.state_subs_.size() == 2);
    const auto before = b;
    std::string c;
    reg.acquire(&api, s0, "sensor.a_longer_entity_id_than_before", "state_class", [&](esphome::StringRef v) { c = v.str(); });
    assert(api.state_subs_.size() == 2 && rows_for(api, "sensor.a_longer_entity_id_than_before") == 1);
    api.deliver("sensor.a_longer_entity_id_than_before", "state_class", "measurement");
    api.deliver("light.desk", "", "late");  // HA may still forward the old pair.
    assert(c == "measurement" && b == before);
    assert(reg.stats(&api).api_rows == 2);
  }

  // keep_entity: replacing a slot keeps listeners on the entity it still shows.
  {
    esphome::api::APIServer api;
    Registry reg;
    const auto s = owner(Kind::PRIMARY, 3);
    for (const char *attr : {"", "brightness"}) reg.acquire(&api, s, "light.a", attr, [](esphome::StringRef) {});
    reg.acquire(&api, s, "sensor.old", "", [](esphome::StringRef) {});
    const std::string keep = "light.a";
    reg.release(s, &keep);
    assert(reg.owns(s, "light.a") && !reg.owns(s, "sensor.old"));
    reg.tick(&api, 10000);
    assert(rows_for(api, "light.a") == 2 && rows_for(api, "sensor.old") == 0);
  }

  // Live HA session: announcements, settle delay, stale pairs.
  {
    esphome::api::APIServer api;
    api.clients.push_back(std::make_unique<esphome::api::Client>());
    auto &client = *api.clients[0];
    api.subscribed = true;
    Registry reg;
    reg.tick(&api, 0);  // Session starts.
    const auto s0 = owner(Kind::PRIMARY, 0), s1 = owner(Kind::SECONDARY, 0);
    reg.acquire(&api, s0, "sensor.t", "", [](esphome::StringRef) {});
    reg.acquire(&api, s0, "sensor.t", "unit_of_measurement", [](esphome::StringRef) {});
    assert(client.sent.empty());  // Sent from the main-loop tick.
    reg.tick(&api, 100);
    assert(client.sent.size() == 2 && !client.sent[0].once && client.sent[0].entity_id.value == "sensor.t");
    // A second owner of a tracked pair needs the current value only.
    reg.acquire(&api, s1, "sensor.t", "", [](esphome::StringRef) {});
    reg.tick(&api, 200);
    assert(client.sent.size() == 3 && client.sent[2].once);

    // Transport backpressure keeps the queue for the next tick.
    for (int i = 0; i < 10; ++i)
      reg.acquire(&api, owner(Kind::PRIMARY, 5), "sensor.n" + std::to_string(i), "", [](esphome::StringRef) {});
    client.room = 2;
    reg.tick(&api, 300);
    assert(client.sent.size() == 5);
    client.room = 1000;
    reg.tick(&api, 400);
    assert(client.sent.size() == 5 + onx_subs::ANNOUNCE_BUDGET);
    reg.tick(&api, 500);
    assert(client.sent.size() == 13);

    // Released while the session replays: compaction waits for it to settle.
    reg.release(s0);
    reg.release(s1);
    reg.tick(&api, 4000);
    assert(rows_for(api, "sensor.t") == 2);
    reg.tick(&api, 10000);
    assert(rows_for(api, "sensor.t") == 0);
    assert(reg.stale_count() == 2);  // HA still forwards them.
    // Re-acquired in the same session: the parked row again, but only a value request.
    const auto before = client.sent.size();
    reg.acquire(&api, s0, "sensor.t", "", [](esphome::StringRef) {});
    reg.tick(&api, 10100);
    assert(rows_for(api, "sensor.t") == 1 && client.sent.size() == before + 1 && client.sent.back().once);
    assert(reg.stale_count() == 1);
    // A new connection forgets stale pairs and announcements.
    api.subscribed = false;
    reg.tick(&api, 10200);
    assert(reg.stale_count() == 0);
    // While a connection is being set up its replay may have passed the parked
    // rows: a new pair is appended, so the replay still reaches it.
    const auto table = api.state_subs_.size();
    reg.acquire(&api, s1, "sensor.late", "", [](esphome::StringRef) {});
    assert(api.state_subs_.size() == table + 1);
    // Offline, the next connection replays everything: reuse a parked row.
    api.clients.clear();
    reg.tick(&api, 10300);
    reg.acquire(&api, s1, "sensor.offline", "", [](esphome::StringRef) {});
    assert(api.state_subs_.size() == table + 1 && rows_for(api, "sensor.offline") == 1);
  }

  // Too many stale pairs advise one reconnect; compact_now ignores the debounce.
  {
    esphome::api::APIServer api;
    api.clients.push_back(std::make_unique<esphome::api::Client>());
    api.subscribed = true;
    Registry reg;
    reg.tick(&api, 0);
    const auto s = owner(Kind::PRIMARY, 9);
    for (size_t i = 0; i < onx_subs::STALE_RECONNECT_LIMIT; ++i)
      reg.acquire(&api, s, "sensor.x" + std::to_string(i), "", [](esphome::StringRef) {});
    reg.tick(&api, 100);
    reg.release(s);
    reg.compact_now(&api);
    for (const auto &row : api.state_subs_) assert(row.once);  // All parked.
    assert(reg.entry_count() == 0);
    assert(reg.tick(&api, 20000));
    assert(!reg.tick(&api, 20100));
  }

  // Re-entrant dispatch: a callback that replaces its own subscription.
  {
    esphome::api::APIServer api;
    Registry reg;
    const auto s = owner(Kind::GESTURE, 2);
    int hits = 0, next_hits = 0;
    reg.acquire(&api, s, "input_number.a", "", [&](esphome::StringRef) {
      ++hits;
      reg.release(s);
      reg.acquire(&api, s, "input_number.b", "", [&](esphome::StringRef) { ++next_hits; });
    });
    api.deliver("input_number.a", "", "1");
    assert(hits == 1 && api.state_subs_.size() == 1);  // Deferred while ESPHome iterates.
    api.deliver("input_number.a", "", "2");
    assert(hits == 1);  // Released listener is skipped.
    reg.tick(&api, 100);
    assert(rows_for(api, "input_number.b") == 1);
    api.deliver("input_number.b", "", "3");
    assert(next_hits == 1);
    reg.tick(&api, 5000);
    assert(rows_for(api, "input_number.a") == 0 && reg.entry_count() == 1);
  }

  std::puts("Subscriptions passed: shared rows, release, revive, compaction, live announcements, backpressure, stale reconnect, re-entrancy");
}
