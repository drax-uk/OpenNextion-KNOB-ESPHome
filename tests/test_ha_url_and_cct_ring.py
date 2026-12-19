import re
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def extract_function(source: str, signature: str) -> str:
    start = source.index(signature + " {")
    brace = source.index("{", start)
    depth = 0
    for i in range(brace, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start : i + 1]
    raise AssertionError(f"Unclosed function: {signature}")


class HaUrlAndCctRingTests(unittest.TestCase):
    def test_build_ha_urls_accept_https(self):
        source = (ROOT / "custom_logic.h").read_text()
        fns = "\n\n".join(
            extract_function(source, sig)
            for sig in (
                "inline bool is_valid_ha_host_char(char ch)",
                "inline std::string build_ha_websocket_url(const std::string &raw_host)",
                "inline std::string build_ha_http_state_url(const std::string &raw_host, const std::string &entity_id)",
            )
        )
        harness = f"""
#include <cassert>
#include <cctype>
#include <cstring>
#include <string>

static const char *TAG = "test";
#define ESP_LOGW(...) ((void)0)

inline std::string trim_copy(const std::string &s) {{
  size_t b = 0, e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}}

{fns}

int main() {{
  assert(build_ha_http_state_url("https://ha.example.com", "sensor.test") == "https://ha.example.com/api/states/sensor.test");
  assert(build_ha_http_state_url("https://ha.example.com:8123", "sensor.test") == "https://ha.example.com:8123/api/states/sensor.test");
  assert(build_ha_http_state_url("https://ha.example.com/lovelace/0", "sensor.test") == "https://ha.example.com/api/states/sensor.test");
  assert(build_ha_http_state_url("http://ha.local:8123", "sensor.test") == "http://ha.local:8123/api/states/sensor.test");
  assert(build_ha_http_state_url("homeassistant.local", "sensor.test") == "http://homeassistant.local:8123/api/states/sensor.test");
  assert(build_ha_http_state_url("", "sensor.test") == "http://homeassistant.local:8123/api/states/sensor.test");
  assert(build_ha_http_state_url("https://", "sensor.test").empty());
  assert(build_ha_http_state_url("https:///path", "sensor.test").empty());
  assert(build_ha_http_state_url("https://:8123", "sensor.test").empty());
  assert(build_ha_http_state_url("https://user:pass@ha.local", "sensor.test").empty());

  assert(build_ha_websocket_url("https://ha.example.com") == "wss://ha.example.com/api/websocket");
  assert(build_ha_websocket_url("https://ha.example.com:8123") == "wss://ha.example.com:8123/api/websocket");
  assert(build_ha_websocket_url("wss://ha.example.com") == "wss://ha.example.com/api/websocket");
  assert(build_ha_websocket_url("http://ha.local:8123") == "ws://ha.local:8123/api/websocket");
  assert(build_ha_websocket_url("homeassistant.local") == "ws://homeassistant.local:8123/api/websocket");
  assert(build_ha_websocket_url("https://").empty());
  return 0;
}}
"""
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / "test_ha_url.cpp"
            exe = Path(tmp) / "test_ha_url"
            cpp.write_text(harness)
            subprocess.run(["c++", "-std=c++17", str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_device_cct_gradient_is_cool_to_warm(self):
        tree = ET.parse(ROOT / "assets/light_cct_gradient.svg")
        ns = {"svg": "http://www.w3.org/2000/svg"}
        stops = tree.findall(".//svg:linearGradient[@id='arcGradient']/svg:stop", ns)
        self.assertGreaterEqual(len(stops), 2)
        first = stops[0].attrib["stop-color"].upper()
        last = stops[-1].attrib["stop-color"].upper()
        self.assertEqual(first, "#DCEBFF")
        self.assertEqual(last, "#FFB347")

    def test_web_preview_cct_gradient_is_cool_to_warm(self):
        app = (ROOT / "my_components/onx_config_web/config_app.h").read_text()
        self.assertIn("220+(255-220)*t,235+(179-235)*t,255+(71-255)*t", app)
        self.assertNotIn("255+(220-255)*t,179+(235-179)*t,71+(255-71)*t", app)


if __name__ == "__main__":
    unittest.main()
