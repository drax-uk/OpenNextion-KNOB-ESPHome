#include "ili9xxx_display.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef USE_ESP32
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#endif
#ifdef USE_ILI9XXX_QUEUED_SPI
#include "driver/spi_master.h"
#include "esp_lcd_io_spi.h"
#endif

namespace esphome {
namespace ili9xxx {

static const uint16_t SPI_SETUP_US = 100;         // estimated fixed overhead in microseconds for an SPI write
static const uint16_t SPI_MAX_BLOCK_SIZE = 4092;  // Max size of continuous SPI transfer
// Internal DMA buffer for PSRAM pixel data (a multiple of 2 and 3 bytes). Without it
// the SPI driver allocates a bounce buffer as large as each flush (up to ~38 KB),
// which fails once internal RAM is fragmented and freezes the screen.
static const size_t DMA_BOUNCE_SIZE = 4092;
static const uint16_t COLD_BOOT_SETTLE_MS = 120;  // Give the GC9A01A panel time to stabilize after ESP32 power-on.
static const uint16_t RESET_PULSE_MS = 20;        // Keep the reset pulse width unchanged from upstream defaults.
static const uint16_t POST_RESET_SETTLE_MS = 120; // Longer post-reset wait helps on boards that only wake after manual reset.

#ifdef USE_ILI9XXX_QUEUED_SPI
static constexpr size_t QUEUED_DMA_BLOCK_SIZE = 16 * 1024;
static constexpr size_t PSRAM_DMA_ALIGNMENT = 32;

bool ILI9XXXDisplay::setup_queued_spi_() {
  spi_bus_config_t bus{};
  bus.sclk_io_num = this->queued_clk_;
  bus.mosi_io_num = this->queued_mosi_;
  bus.miso_io_num = bus.quadwp_io_num = bus.quadhd_io_num = -1;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.max_transfer_sz = QUEUED_DMA_BLOCK_SIZE;
  // Keep the ISR on the setup/main-loop core. ESP-IDF 5.5's bus-lock
  // completion path can dereference acquiring_dev after another core clears
  // it in release_bus (espressif/esp-idf#18527).
  this->queued_core_ = xPortGetCoreID();
  bus.isr_cpu_id = this->queued_core_ == 0 ? ESP_INTR_CPU_AFFINITY_0 : ESP_INTR_CPU_AFFINITY_1;
  auto error = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
  if (error != ESP_OK) {
    ESP_LOGE(TAG, "LCD SPI bus initialization failed: %s", esp_err_to_name(error));
    return false;
  }

  this->queued_done_ = xSemaphoreCreateBinary();
  esp_lcd_panel_io_spi_config_t io{};
  io.cs_gpio_num = static_cast<gpio_num_t>(this->queued_cs_);
  io.dc_gpio_num = static_cast<gpio_num_t>(this->queued_dc_);
  io.pclk_hz = this->data_rate_;
  io.lcd_cmd_bits = io.lcd_param_bits = 8;
  io.trans_queue_depth = 4;
  io.flags.psram_dma_direct = true;
  io.user_ctx = this;
  io.on_color_trans_done = [](esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *context) {
    auto *lcd = static_cast<ILI9XXXDisplay *>(context);
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(lcd->queued_done_, &woken);
    return woken == pdTRUE;
  };
  if (this->queued_done_ != nullptr && this->dma_bounce_ != nullptr) {
    error = esp_lcd_new_panel_io_spi(SPI2_HOST, &io, &this->queued_io_);
    if (error == ESP_OK) {
      ESP_LOGI(TAG, "Queued LCD SPI DMA enabled");
      return true;
    }
  } else {
    error = ESP_ERR_NO_MEM;
  }
  if (this->queued_done_ != nullptr) vSemaphoreDelete(this->queued_done_);
  this->queued_done_ = nullptr;
  spi_bus_free(SPI2_HOST);
  ESP_LOGE(TAG, "LCD SPI panel I/O initialization failed: %s", esp_err_to_name(error));
  return false;
}

bool ILI9XXXDisplay::queue_pixels_(const uint8_t *data, size_t length) {
  if (this->queued_write_failed_) return false;
  const int command = this->queued_ram_write_ ? ILI9XXX_RAMWR : -1;
  this->queued_ram_write_ = false;
  auto error = esp_lcd_panel_io_tx_color(this->queued_io_, command, data, length);
  if (error == ESP_OK && xSemaphoreTake(this->queued_done_, pdMS_TO_TICKS(250)) == pdTRUE) return true;

  // Submission can fail after earlier chunks were queued. Drain them before
  // returning the draw buffer to LVGL or overwriting the DMA staging buffer.
  esp_lcd_panel_io_tx_param(this->queued_io_, -1, nullptr, 0);
  xSemaphoreTake(this->queued_done_, 0);
  this->queued_write_failed_ = true;
  ESP_LOGW(TAG, "LCD color transfer failed: %s", esp_err_to_name(error == ESP_OK ? ESP_ERR_TIMEOUT : error));
  return false;
}

void ILI9XXXDisplay::write_queued_param_(int command, const void *data, size_t length) {
  const auto error = esp_lcd_panel_io_tx_param(this->queued_io_, command, data, length);
  if (error != ESP_OK) ESP_LOGW(TAG, "LCD command transfer failed: %s", esp_err_to_name(error));
}
#endif

#if defined(USE_ESP32) && defined(USE_LVGL)
static constexpr EventBits_t TRANSFER_IDLE = BIT0;

void ILI9XXXDisplay::enable_lvgl_pipeline(lv_display_t *display) {
  if (display == nullptr || this->is_failed() || this->pixel_worker_handle_ != nullptr ||
      this->is_18bitdisplay_ || this->rotation_ != display::DISPLAY_ROTATION_0_DEGREES ||
      lv_display_get_rotation(display) != LV_DISPLAY_ROTATION_0 ||
      lv_display_get_color_format(display) != LV_COLOR_FORMAT_RGB565_SWAPPED)
    return;

  auto *first = lv_display_get_buf_active(display);
  if (first == nullptr || lv_display_get_render_mode(display) != LV_DISPLAY_RENDER_MODE_PARTIAL)
    return;
  auto *second = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, first->data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (second != nullptr)
    this->transfer_done_ = xEventGroupCreate();
  BaseType_t worker_core = portNUM_PROCESSORS > 1 ? 1 - xPortGetCoreID() : tskNO_AFFINITY;
#ifdef USE_ILI9XXX_QUEUED_SPI
  // Both the pixel worker and main-loop panel commands must share the SPI
  // interrupt's core so release_bus cannot race its completion handler.
  if (this->queued_io_ != nullptr) worker_core = this->queued_core_;
#endif
  if (this->transfer_done_ == nullptr ||
      xTaskCreatePinnedToCore(pixel_worker_, "onx_lcd", 3072, this, 2, &this->pixel_worker_handle_,
                              worker_core) != pdPASS) {
    if (this->transfer_done_ != nullptr) vEventGroupDelete(this->transfer_done_);
    this->transfer_done_ = nullptr;
    heap_caps_free(second);
    ESP_LOGW(TAG, "LCD pipeline allocation failed; using synchronous LVGL transfers");
    return;
  }
  xEventGroupSetBits(this->transfer_done_, TRANSFER_IDLE);
  const auto bytes = first->data_size;
  lv_display_set_buffers(display, first->data, second, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_driver_data(display, this);
  lv_display_set_flush_wait_cb(display, wait_for_flush_);
  lv_display_set_flush_cb(display, flush_pixels_);
  ESP_LOGI(TAG, "Double-buffered LCD transfers enabled (%u bytes per draw buffer)", static_cast<unsigned>(bytes));
}

// 16.16 fixed-point inverse mapping keeps floating-point work out of flushes.
static constexpr int32_t ROTATION_SCALE = 1 << 16;

void ILI9XXXDisplay::set_fine_rotation(int degrees, lv_display_t *display) {
  degrees = std::clamp(degrees, -25, 25);
  if (degrees == this->fine_rotation_ || this->is_failed() ||
      this->is_18bitdisplay_ || this->width_ <= 0 || this->height_ <= 0)
    return;

  this->wait_for_pixel_transfer_();
  if (degrees == 0) {
    heap_caps_free(this->rotated_pixels_);
    this->rotated_pixels_ = nullptr;
  } else {
    // Retain the source across LVGL flushes so interpolation can sample across
    // adjacent dirty rectangles. The source has a one-pixel black border.
    const auto bytes = 2 * (static_cast<size_t>(this->width_) * this->height_ +
                             static_cast<size_t>(this->width_ + 2) * (this->height_ + 2));
    if (this->rotated_pixels_ == nullptr)
      this->rotated_pixels_ = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (this->rotated_pixels_ == nullptr) {
      ESP_LOGW(TAG, "Insufficient PSRAM for fine display rotation");
      return;
    }
    const auto radians = degrees * (3.14159265358979323846 / 180.0);
    this->rotation_cos_ = std::lround(std::cos(radians) * ROTATION_SCALE);
    this->rotation_sin_ = std::lround(std::sin(radians) * ROTATION_SCALE);
    std::memset(this->rotated_pixels_, 0, bytes);
    this->rotation_needs_refresh_ = true;
  }
  this->fine_rotation_ = degrees;
  if (display != nullptr) {
    if (auto *screen = lv_display_get_screen_active(display))
      lv_obj_invalidate(screen);
  }
}

static inline uint16_t read_rgb565_be(const uint8_t *pixel) {
  return (static_cast<uint16_t>(pixel[0]) << 8) | pixel[1];
}

static inline uint16_t interpolate_rgb565(const uint8_t *top, const uint8_t *bottom, unsigned fx, unsigned fy) {
  const unsigned a = read_rgb565_be(top), b = read_rgb565_be(top + 2);
  const unsigned c = read_rgb565_be(bottom), d = read_rgb565_be(bottom + 2);
  const unsigned wa = (16 - fx) * (16 - fy), wb = fx * (16 - fy);
  const unsigned wc = (16 - fx) * fy, wd = fx * fy;
  const auto channel = [&](unsigned shift, unsigned mask) {
    return ((((a >> shift) & mask) * wa + ((b >> shift) & mask) * wb +
             ((c >> shift) & mask) * wc + ((d >> shift) & mask) * wd + 128) >> 8) << shift;
  };
  return channel(11, 31) | channel(5, 63) | channel(0, 31);
}

void ILI9XXXDisplay::rotate_pixels_(int &x, int &y, int &w, int &h, const uint8_t *&pixels,
                                   int &x_offset, int &y_offset, int &x_pad) {
  const int width = this->width_, height = this->height_;
  const int32_t c = this->rotation_cos_, s = this->rotation_sin_;
  // Destination center maps back to the source center.
  const int32_t bias_x = (ROTATION_SCALE - c) * (width - 1) / 2 - s * (height - 1) / 2;
  const int32_t bias_y = (ROTATION_SCALE - c) * (height - 1) / 2 + s * (width - 1) / 2;
  const int stride = x_offset + w + x_pad;
  const auto *source = pixels + (y_offset * stride + x_offset) * 2;
  const int source_stride = (width + 2) * 2;
  auto *source_frame = this->rotated_pixels_ + width * height * 2;
  for (int row = 0; row < h; ++row) {
    std::memcpy(source_frame + (y + row + 1) * source_stride + (x + 1) * 2,
                source + row * stride * 2, w * 2);
  }
  // An output sample can depend on a changed pixel anywhere in its 2x2 neighborhood.
  const int dirty_left = x - 1, dirty_top = y - 1;
  int min_x = width, min_y = height, max_x = -1, max_y = -1;
  for (int dy = 0; dy < height; ++dy) {
    int32_t sx_fixed = bias_x + dy * s;
    int32_t sy_fixed = bias_y + dy * c;
    int first = width, last = -1;
    auto *dst = this->rotated_pixels_ + dy * width * 2;
    for (int dx = 0; dx < width; ++dx, sx_fixed += c, sy_fixed -= s, dst += 2) {
      const int sx = sx_fixed >> 16, sy = sy_fixed >> 16;
      if (static_cast<unsigned>(sx - dirty_left) > static_cast<unsigned>(w) ||
          static_cast<unsigned>(sy - dirty_top) > static_cast<unsigned>(h))
        continue;
      const auto *top = source_frame + (sy + 1) * source_stride + (sx + 1) * 2;
      const auto color = interpolate_rgb565(top, top + source_stride,
                                            (sx_fixed >> 12) & 15, (sy_fixed >> 12) & 15);
      dst[0] = color >> 8;
      dst[1] = color;
      if (first == width)
        first = dx;
      last = dx;
    }
    if (last >= 0) {
      min_x = std::min(min_x, first);
      max_x = std::max(max_x, last);
      min_y = std::min(min_y, dy);
      max_y = dy;
    }
  }
  if (this->rotation_needs_refresh_) {
    min_x = min_y = 0;
    max_x = width - 1;
    max_y = height - 1;
    this->rotation_needs_refresh_ = false;
  }
  x = x_offset = min_x;
  y = y_offset = min_y;
  w = max_x - min_x + 1;
  h = max_y - min_y + 1;
  x_pad = width - x - w;
  pixels = this->rotated_pixels_;
}

void ILI9XXXDisplay::flush_pixels_(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
  auto *lcd = static_cast<ILI9XXXDisplay *>(lv_display_get_driver_data(display));
  lcd->transfer_area_ = *area;
  lcd->transfer_pixels_ = pixels;
  xEventGroupClearBits(lcd->transfer_done_, TRANSFER_IDLE);
  xTaskNotifyGive(lcd->pixel_worker_handle_);
}

void ILI9XXXDisplay::wait_for_flush_(lv_display_t *display) {
  static_cast<ILI9XXXDisplay *>(lv_display_get_driver_data(display))->wait_for_pixel_transfer_();
}

void ILI9XXXDisplay::pixel_worker_(void *arg) {
  auto *lcd = static_cast<ILI9XXXDisplay *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const auto area = lcd->transfer_area_;
    lcd->draw_pixels_at(area.x1, area.y1, lv_area_get_width(&area), lv_area_get_height(&area),
                        lcd->transfer_pixels_, display::COLOR_ORDER_RGB, display::COLOR_BITNESS_565, true, 0, 0, 0);
    xEventGroupSetBits(lcd->transfer_done_, TRANSFER_IDLE);
  }
}
#endif

void ILI9XXXDisplay::wait_for_pixel_transfer_() {
#if defined(USE_ESP32) && defined(USE_LVGL)
  if (this->transfer_done_ != nullptr && xTaskGetCurrentTaskHandle() != this->pixel_worker_handle_)
    xEventGroupWaitBits(this->transfer_done_, TRANSFER_IDLE, pdFALSE, pdTRUE, portMAX_DELAY);
#endif
}

// store a 16 bit value in a buffer, big endian.
static inline void put16_be(uint8_t *buf, uint16_t value) {
  buf[0] = value >> 8;
  buf[1] = value;
}

void ILI9XXXDisplay::set_madctl() {
  // custom x/y transform and color order
  uint8_t mad = this->color_order_ == display::COLOR_ORDER_BGR ? MADCTL_BGR : MADCTL_RGB;
  if (this->swap_xy_)
    mad |= MADCTL_MV;
  if (this->mirror_x_)
    mad |= MADCTL_MX;
  if (this->mirror_y_)
    mad |= MADCTL_MY;
  this->command(ILI9XXX_MADCTL);
  this->data(mad);
  esph_log_d(TAG, "Wrote MADCTL 0x%02X", mad);
}

void ILI9XXXDisplay::setup() {
#ifdef USE_ESP32
  this->dma_bounce_ = static_cast<uint8_t *>(heap_caps_malloc(DMA_BOUNCE_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (this->dma_bounce_ == nullptr)
    ESP_LOGW(TAG, "No internal DMA buffer; PSRAM pixels are sent in small blocks");
#endif
  this->setup_pins_();
  if (this->is_failed()) return;
  this->init_lcd_(this->init_sequence_);
  this->init_lcd_(this->extra_init_sequence_.data());
  switch (this->pixel_mode_) {
    case PIXEL_MODE_16:
      if (this->is_18bitdisplay_) {
        this->command(ILI9XXX_PIXFMT);
        this->data(0x55);
        this->is_18bitdisplay_ = false;
      }
      break;
    case PIXEL_MODE_18:
      if (!this->is_18bitdisplay_) {
        this->command(ILI9XXX_PIXFMT);
        this->data(0x66);
        this->is_18bitdisplay_ = true;
      }
      break;
    default:
      break;
  }

  this->set_madctl();
  this->command(this->pre_invertcolors_ ? ILI9XXX_INVON : ILI9XXX_INVOFF);
  this->x_low_ = this->width_;
  this->y_low_ = this->height_;
  this->x_high_ = 0;
  this->y_high_ = 0;
}

void ILI9XXXDisplay::alloc_buffer_() {
  if (this->buffer_color_mode_ == BITS_16) {
    this->init_internal_(this->get_buffer_length_() * 2);
  } else {
    this->init_internal_(this->get_buffer_length_());
  }
  if (this->buffer_ == nullptr) {
    this->mark_failed();
  }
}

void ILI9XXXDisplay::setup_pins_() {
  this->dc_pin_->setup();  // OUTPUT
  this->dc_pin_->digital_write(false);
  if (this->reset_pin_ != nullptr) {
    this->reset_pin_->setup();  // OUTPUT
    this->reset_pin_->digital_write(true);
    // On this hardware the LCD sometimes misses the very first init after power-on.
    // Holding reset high for a little longer before the reset pulse makes cold boots
    // behave like the later manual RESET press that users observed as reliable.
    delay(COLD_BOOT_SETTLE_MS);
  }

#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_clk_ >= 0) {
    if (!this->setup_queued_spi_()) {
      this->mark_failed();
      return;
    }
  } else
#endif
  {
    this->spi_setup();
  }

  this->reset_();
}

void ILI9XXXDisplay::dump_config() {
  LOG_DISPLAY("", "ili9xxx", this);
  ESP_LOGCONFIG(TAG,
                "  Width Offset: %u\n"
                "  Height Offset: %u",
                this->offset_x_, this->offset_y_);
  switch (this->buffer_color_mode_) {
    case BITS_8_INDEXED:
      ESP_LOGCONFIG(TAG, "  Color mode: 8bit Indexed");
      break;
    case BITS_16:
      ESP_LOGCONFIG(TAG, "  Color mode: 16bit");
      break;
    default:
      ESP_LOGCONFIG(TAG, "  Color mode: 8bit 332 mode");
      break;
  }
  if (this->is_18bitdisplay_) {
    ESP_LOGCONFIG(TAG, "  18-Bit Mode: YES");
  }
  ESP_LOGCONFIG(TAG, "  Data rate: %dMHz", (unsigned) (this->data_rate_ / 1000000));

  LOG_PIN("  Reset Pin: ", this->reset_pin_);
  LOG_PIN("  CS Pin: ", this->cs_);
  LOG_PIN("  DC Pin: ", this->dc_pin_);
  LOG_PIN("  Busy Pin: ", this->busy_pin_);
  ESP_LOGCONFIG(TAG,
                "  Color order: %s\n"
                "  Swap_xy: %s\n"
                "  Mirror_x: %s\n"
                "  Mirror_y: %s\n"
                "  Invert colors: %s",
                this->color_order_ == display::COLOR_ORDER_BGR ? "BGR" : "RGB", YESNO(this->swap_xy_),
                YESNO(this->mirror_x_), YESNO(this->mirror_y_), YESNO(this->pre_invertcolors_));

  if (this->is_failed()) {
    ESP_LOGCONFIG(TAG, "  => Failed to init Memory: YES!");
  }
  LOG_UPDATE_INTERVAL(this);
}

float ILI9XXXDisplay::get_setup_priority() const { return setup_priority::HARDWARE; }

void ILI9XXXDisplay::fill(Color color) {
  if (!this->check_buffer_())
    return;

  // If clipping is active, fall back to base implementation
  if (this->get_clipping().is_set()) {
    Display::fill(color);
    return;
  }

  uint16_t new_color = 0;
  this->x_low_ = 0;
  this->y_low_ = 0;
  this->x_high_ = this->get_width_internal() - 1;
  this->y_high_ = this->get_height_internal() - 1;
  switch (this->buffer_color_mode_) {
    case BITS_8_INDEXED:
      new_color = display::ColorUtil::color_to_index8_palette888(color, this->palette_);
      break;
    case BITS_16:
      new_color = display::ColorUtil::color_to_565(color);
      {
        const uint32_t buffer_length_16_bits = this->get_buffer_length_() * 2;
        if (((uint8_t) (new_color >> 8)) == ((uint8_t) new_color)) {
          // Upper and lower is equal can use quicker memset operation. Takes ~20ms.
          memset(this->buffer_, (uint8_t) new_color, buffer_length_16_bits);
        } else {
          for (uint32_t i = 0; i < buffer_length_16_bits; i = i + 2) {
            this->buffer_[i] = (uint8_t) (new_color >> 8);
            this->buffer_[i + 1] = (uint8_t) new_color;
          }
        }
      }
      return;
    default:
      new_color = display::ColorUtil::color_to_332(color, display::ColorOrder::COLOR_ORDER_RGB);
      break;
  }
  memset(this->buffer_, (uint8_t) new_color, this->get_buffer_length_());
}

void HOT ILI9XXXDisplay::draw_absolute_pixel_internal(int x, int y, Color color) {
  if (x >= this->get_width_internal() || x < 0 || y >= this->get_height_internal() || y < 0) {
    return;
  }
  if (!this->check_buffer_())
    return;
  uint32_t pos = (y * width_) + x;
  uint16_t new_color;
  bool updated = false;
  switch (this->buffer_color_mode_) {
    case BITS_8_INDEXED:
      new_color = display::ColorUtil::color_to_index8_palette888(color, this->palette_);
      break;
    case BITS_16:
      pos = pos * 2;
      new_color = display::ColorUtil::color_to_565(color, display::ColorOrder::COLOR_ORDER_RGB);
      if (this->buffer_[pos] != (uint8_t) (new_color >> 8)) {
        this->buffer_[pos] = (uint8_t) (new_color >> 8);
        updated = true;
      }
      pos = pos + 1;
      new_color = new_color & 0xFF;
      break;
    default:
      new_color = display::ColorUtil::color_to_332(color, display::ColorOrder::COLOR_ORDER_RGB);
      break;
  }

  if (this->buffer_[pos] != new_color) {
    this->buffer_[pos] = new_color;
    updated = true;
  }
  if (updated) {
    // low and high watermark may speed up drawing from buffer
    if (x < this->x_low_)
      this->x_low_ = x;
    if (y < this->y_low_)
      this->y_low_ = y;
    if (x > this->x_high_)
      this->x_high_ = x;
    if (y > this->y_high_)
      this->y_high_ = y;
  }
}

void ILI9XXXDisplay::update() {
  this->wait_for_pixel_transfer_();
#ifdef USE_ILI9XXX_QUEUED_SPI
  std::lock_guard lock(this->panel_mutex_);
#endif
  if (this->prossing_update_) {
    this->need_update_ = true;
    return;
  }
  this->prossing_update_ = true;
  do {
    this->need_update_ = false;
    this->do_update_();
  } while (this->need_update_);
  this->prossing_update_ = false;
  this->display_();
}

void ILI9XXXDisplay::display_() {
  // check if something was displayed
  if ((this->x_high_ < this->x_low_) || (this->y_high_ < this->y_low_)) {
    return;
  }

  // we will only update the changed rows to the display
  size_t const w = this->x_high_ - this->x_low_ + 1;
  size_t const h = this->y_high_ - this->y_low_ + 1;

  size_t mhz = this->data_rate_ / 1000000;
  // estimate time for a single write
  size_t sw_time = this->width_ * h * 16 / mhz + this->width_ * h * 2 / SPI_MAX_BLOCK_SIZE * SPI_SETUP_US * 2;
  // estimate time for multiple writes
  size_t mw_time = (w * h * 16) / mhz + w * h * 2 / ILI9XXX_TRANSFER_BUFFER_SIZE * SPI_SETUP_US;
  ESP_LOGV(TAG,
           "Start display(xlow:%d, ylow:%d, xhigh:%d, yhigh:%d, width:%d, "
           "height:%zu, mode=%d, 18bit=%d, sw_time=%zuus, mw_time=%zuus)",
           this->x_low_, this->y_low_, this->x_high_, this->y_high_, w, h, this->buffer_color_mode_,
           this->is_18bitdisplay_, sw_time, mw_time);
  auto now = millis();
  if (this->buffer_color_mode_ == BITS_16 && !this->is_18bitdisplay_ && sw_time < mw_time) {
    // 16 bit mode maps directly to display format
    ESP_LOGV(TAG, "Doing single write of %zu bytes", this->width_ * h * 2);
    set_addr_window_(0, this->y_low_, this->width_ - 1, this->y_high_);
    this->write_pixels_(this->buffer_ + this->y_low_ * this->width_ * 2, h * this->width_ * 2);
  } else {
    ESP_LOGV(TAG, "Doing multiple write");
    uint8_t transfer_buffer[ILI9XXX_TRANSFER_BUFFER_SIZE];
    size_t rem = h * w;  // remaining number of pixels to write
    set_addr_window_(this->x_low_, this->y_low_, this->x_high_, this->y_high_);
    size_t idx = 0;    // index into transfer_buffer
    size_t pixel = 0;  // pixel number offset
    size_t pos = this->y_low_ * this->width_ + this->x_low_;
    while (rem-- != 0) {
      uint16_t color_val;
      switch (this->buffer_color_mode_) {
        case BITS_8:
          color_val = display::ColorUtil::color_to_565(display::ColorUtil::rgb332_to_color(this->buffer_[pos++]));
          break;
        case BITS_8_INDEXED:
          color_val = display::ColorUtil::color_to_565(
              display::ColorUtil::index8_to_color_palette888(this->buffer_[pos++], this->palette_));
          break;
        default:  // case BITS_16:
          color_val = (this->buffer_[pos * 2] << 8) + this->buffer_[pos * 2 + 1];
          pos++;
          break;
      }
      if (this->is_18bitdisplay_) {
        transfer_buffer[idx++] = (uint8_t) ((color_val & 0xF800) >> 8);  // Blue
        transfer_buffer[idx++] = (uint8_t) ((color_val & 0x7E0) >> 3);   // Green
        transfer_buffer[idx++] = (uint8_t) (color_val << 3);             // Red
      } else {
        put16_be(transfer_buffer + idx, color_val);
        idx += 2;
      }
      if (idx == sizeof(transfer_buffer)) {
        this->write_pixels_(transfer_buffer, idx);
        idx = 0;
        App.feed_wdt();
      }
      // end of line? Skip to the next.
      if (++pixel == w) {
        pixel = 0;
        pos += this->width_ - w;
      }
    }
    // flush any balance.
    if (idx != 0) {
      this->write_pixels_(transfer_buffer, idx);
    }
  }
  this->end_data_();
  ESP_LOGV(TAG, "Data write took %dms", (unsigned) (millis() - now));
  // invalidate watermarks
  this->x_low_ = this->width_;
  this->y_low_ = this->height_;
  this->x_high_ = 0;
  this->y_high_ = 0;
}

// note that this bypasses the buffer and writes directly to the display.
void ILI9XXXDisplay::write_pixels_(const uint8_t *data, size_t length) {
#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_io_ != nullptr) {
    if (length == 0 || this->queued_write_failed_) return;
    const bool aligned = reinterpret_cast<uintptr_t>(data) % PSRAM_DMA_ALIGNMENT == 0 &&
                         length % PSRAM_DMA_ALIGNMENT == 0;
    if (aligned && (esp_ptr_dma_capable(data) || esp_ptr_dma_ext_capable(data))) {
      this->queue_pixels_(data, length);
      return;
    }
    while (length != 0) {
      const auto chunk = std::min(length, DMA_BOUNCE_SIZE);
      std::memcpy(this->dma_bounce_, data, chunk);
      if (!this->queue_pixels_(this->dma_bounce_, chunk)) return;
      data += chunk;
      length -= chunk;
    }
    return;
  }
#endif
#ifdef USE_ESP32
  if (esp_ptr_dma_capable(data) && esp_ptr_internal(data) && (reinterpret_cast<uintptr_t>(data) & 3) == 0) {
    this->write_array(data, length);
    return;
  }
#ifdef USE_SPI_PSRAM_DMA
  // Keep every externally backed transaction cache-line aligned. The SPI
  // delegate otherwise splits at 4092 bytes, misaligning the next chunk.
  constexpr size_t alignment = 64;
  constexpr size_t direct_chunk = SPI_MAX_BLOCK_SIZE / alignment * alignment;
  if (this->psram_dma_ && esp_ptr_dma_ext_capable(data) &&
      reinterpret_cast<uintptr_t>(data) % alignment == 0) {
    while (length >= alignment) {
      const size_t chunk = std::min(length / alignment * alignment, direct_chunk);
      this->write_array(data, chunk);
      data += chunk;
      length -= chunk;
    }
  }
#endif
#endif
  while (length != 0) {
    const size_t chunk = std::min(length, DMA_BOUNCE_SIZE);
    if (this->dma_bounce_ != nullptr) {
      std::memcpy(this->dma_bounce_, data, chunk);
      this->write_array(this->dma_bounce_, chunk);
    } else {
      this->write_array(data, chunk);
    }
    data += chunk;
    length -= chunk;
  }
}

void ILI9XXXDisplay::draw_pixels_at(int x_start, int y_start, int w, int h, const uint8_t *ptr,
                                    display::ColorOrder order, display::ColorBitness bitness, bool big_endian,
                                    int x_offset, int y_offset, int x_pad) {
  this->wait_for_pixel_transfer_();
#ifdef USE_ILI9XXX_QUEUED_SPI
  std::lock_guard lock(this->panel_mutex_);
#endif
  if (w <= 0 || h <= 0)
    return;
  // if color mapping or software rotation is required, hand this off to the parent implementation. This will
  // do color conversion pixel-by-pixel into the buffer and draw it later. If this is happening the user has not
  // configured the renderer well.
  if (this->rotation_ != display::DISPLAY_ROTATION_0_DEGREES || bitness != display::COLOR_BITNESS_565 || !big_endian) {
    display::Display::draw_pixels_at(x_start, y_start, w, h, ptr, order, bitness, big_endian, x_offset, y_offset,
                                     x_pad);
    return;
  }
#if defined(USE_ESP32) && defined(USE_LVGL)
  if (this->rotated_pixels_ != nullptr) {
    this->rotate_pixels_(x_start, y_start, w, h, ptr, x_offset, y_offset, x_pad);
    if (w <= 0 || h <= 0)
      return;
  }
#endif
  this->set_addr_window_(x_start, y_start, x_start + w - 1, y_start + h - 1);
  // x_ and y_offset are offsets into the source buffer, unrelated to our own offsets into the display.
  auto stride = x_offset + w + x_pad;
  if (!this->is_18bitdisplay_) {
    if (stride == w) {
      this->write_pixels_(ptr + static_cast<size_t>(y_offset) * stride * 2, static_cast<size_t>(w) * h * 2);
    } else {
#ifdef USE_ILI9XXX_QUEUED_SPI
      const size_t row_bytes = static_cast<size_t>(w) * 2;
      if (this->queued_io_ != nullptr && row_bytes <= DMA_BOUNCE_SIZE) {
        // JPEG blocks can have padded or clipped scanlines. Pack several
        // visible rows into the existing DMA buffer before joining the queue.
        const size_t rows_per_transfer = DMA_BOUNCE_SIZE / row_bytes;
        const auto *row = ptr + (static_cast<size_t>(y_offset) * stride + x_offset) * 2;
        const size_t source_stride = static_cast<size_t>(stride) * 2;
        size_t remaining = h;
        while (remaining != 0) {
          const size_t rows = std::min(remaining, rows_per_transfer);
          for (size_t i = 0; i < rows; ++i)
            std::memcpy(this->dma_bounce_ + i * row_bytes, row + i * source_stride, row_bytes);
          if (!this->queue_pixels_(this->dma_bounce_, rows * row_bytes)) break;
          remaining -= rows;
          if (remaining != 0) row += rows * source_stride;
        }
        return;  // The queued transport owns chip select.
      }
#endif
      for (size_t y = 0; y != static_cast<size_t>(h); y++) {
        this->write_pixels_(ptr + ((y + y_offset) * stride + x_offset) * 2, w * 2);
      }
    }
  } else {
    // 18 bit mode
    uint8_t transfer_buffer[ILI9XXX_TRANSFER_BUFFER_SIZE * 4];
    ESP_LOGV(TAG, "Doing multiple write");
    size_t rem = h * w;  // remaining number of pixels to write
    size_t idx = 0;      // index into transfer_buffer
    size_t pixel = 0;    // pixel number offset
    ptr += (y_offset * stride + x_offset) * 2;
    while (rem-- != 0) {
      uint8_t hi_byte = *ptr++;
      uint8_t lo_byte = *ptr++;
      transfer_buffer[idx++] = hi_byte & 0xF8;                     // Blue
      transfer_buffer[idx++] = ((hi_byte << 5) | (lo_byte) >> 5);  // Green
      transfer_buffer[idx++] = lo_byte << 3;                       // Red
      if (idx == sizeof(transfer_buffer)) {
        this->write_pixels_(transfer_buffer, idx);
        idx = 0;
        App.feed_wdt();
      }
      // end of line? Skip to the next.
      if (++pixel == static_cast<size_t>(w)) {
        pixel = 0;
        ptr += (x_pad + x_offset) * 2;
      }
    }
    // flush any balance.
    if (idx != 0) {
      this->write_pixels_(transfer_buffer, idx);
    }
  }
  this->end_data_();
}

// should return the total size: return this->get_width_internal() * this->get_height_internal() * 2 // 16bit color
// values per bit is huge
uint32_t ILI9XXXDisplay::get_buffer_length_() { return this->get_width_internal() * this->get_height_internal(); }

void ILI9XXXDisplay::command(uint8_t value) {
  this->wait_for_pixel_transfer_();
#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_io_ != nullptr) {
    std::lock_guard lock(this->panel_mutex_);
    this->write_queued_param_(value, nullptr, 0);
    return;
  }
#endif
  this->start_command_();
  this->write_byte(value);
  this->end_command_();
}

void ILI9XXXDisplay::data(uint8_t value) {
  this->wait_for_pixel_transfer_();
#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_io_ != nullptr) {
    std::lock_guard lock(this->panel_mutex_);
    this->write_queued_param_(-1, &value, 1);
    return;
  }
#endif
  this->start_data_();
  this->write_byte(value);
  this->end_data_();
}

void ILI9XXXDisplay::send_command(uint8_t command_byte, const uint8_t *data_bytes, uint8_t num_data_bytes) {
#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_io_ != nullptr) {
    this->wait_for_pixel_transfer_();
    std::lock_guard lock(this->panel_mutex_);
    this->write_queued_param_(command_byte, data_bytes, num_data_bytes);
    return;
  }
#endif
  this->command(command_byte);  // Send the command byte
  this->start_data_();
  this->write_array(data_bytes, num_data_bytes);
  this->end_data_();
}

void ILI9XXXDisplay::start_command_() {
  this->dc_pin_->digital_write(false);
  this->enable();
}
void ILI9XXXDisplay::start_data_() {
  this->dc_pin_->digital_write(true);
  this->enable();
}

void ILI9XXXDisplay::end_command_() { this->disable(); }
void ILI9XXXDisplay::end_data_() {
#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_io_ != nullptr) return;
#endif
  this->disable();
}

void ILI9XXXDisplay::reset_() {
  if (this->reset_pin_ != nullptr) {
    this->reset_pin_->digital_write(false);
    delay(RESET_PULSE_MS);
    this->reset_pin_->digital_write(true);
    delay(POST_RESET_SETTLE_MS);
  }
}

void ILI9XXXDisplay::init_lcd_(const uint8_t *addr) {
  if (addr == nullptr)
    return;
  uint8_t cmd, x, num_args;
  while ((cmd = *addr++) != 0) {
    x = *addr++;
    if (x == ILI9XXX_DELAY_FLAG) {
      cmd &= 0x7F;
      ESP_LOGV(TAG, "Delay %dms", cmd);
      delay(cmd);
    } else {
      num_args = x & 0x7F;
      ESP_LOGV(TAG, "Command %02X, length %d, bits %02X", cmd, num_args, *addr);
      this->send_command(cmd, addr, num_args);
      addr += num_args;
      if (x & 0x80) {
        ESP_LOGV(TAG, "Delay 150ms");
        delay(150);  // NOLINT
      }
    }
  }
}

// Tell the display controller where we want to draw pixels.
void ILI9XXXDisplay::set_addr_window_(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2) {
  x1 += this->offset_x_;
  x2 += this->offset_x_;
  y1 += this->offset_y_;
  y2 += this->offset_y_;
#ifdef USE_ILI9XXX_QUEUED_SPI
  if (this->queued_io_ != nullptr) {
    uint8_t bounds[4];
    put16_be(bounds, x1);
    put16_be(bounds + 2, x2);
    this->write_queued_param_(ILI9XXX_CASET, bounds, sizeof(bounds));
    put16_be(bounds, y1);
    put16_be(bounds + 2, y2);
    this->write_queued_param_(ILI9XXX_PASET, bounds, sizeof(bounds));
    this->queued_ram_write_ = true;
    this->queued_write_failed_ = false;
    return;
  }
#endif
  this->command(ILI9XXX_CASET);
  this->data(x1 >> 8);
  this->data(x1 & 0xFF);
  this->data(x2 >> 8);
  this->data(x2 & 0xFF);
  this->command(ILI9XXX_PASET);  // Page address set
  this->data(y1 >> 8);
  this->data(y1 & 0xFF);
  this->data(y2 >> 8);
  this->data(y2 & 0xFF);
  this->command(ILI9XXX_RAMWR);  // Write to RAM
  this->start_data_();
}

void ILI9XXXDisplay::invert_colors(bool invert) {
  this->pre_invertcolors_ = invert;
  if (
#ifdef USE_ILI9XXX_QUEUED_SPI
      this->queued_io_ != nullptr ||
#endif
      is_ready()) {
    this->command(invert ? ILI9XXX_INVON : ILI9XXX_INVOFF);
  }
}

int ILI9XXXDisplay::get_width_internal() { return this->width_; }
int ILI9XXXDisplay::get_height_internal() { return this->height_; }

}  // namespace ili9xxx
}  // namespace esphome
