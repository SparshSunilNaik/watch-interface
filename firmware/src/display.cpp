#include "display.h"

#include <driver/ledc.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_st7789.h>
#include <esp_log.h>

#include "board_config.h"

namespace elma::esp {
namespace {

const char* TAG = "elma-display";
constexpr int kBufferLines = 40;  // 240 x 40 x 2 bytes = 19.2 KB per buffer (internal DMA RAM)
esp_lcd_panel_handle_t g_panel = nullptr;

bool on_color_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* ctx) {
  lv_display_flush_ready(static_cast<lv_display_t*>(ctx));
  return false;
}

void flush(lv_display_t* disp, const lv_area_t* a, uint8_t* px) {
  // The panel expects big-endian RGB565 over SPI.
  lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));
  esp_lcd_panel_draw_bitmap(g_panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
  // lv_display_flush_ready() is called from on_color_done when DMA finishes.
}

}  // namespace

bool Display::begin() {
  // Backlight off until the first frame is drawn.
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.duty_resolution = LEDC_TIMER_10_BIT;
  t.timer_num = LEDC_TIMER_0;
  t.freq_hz = 5000;
  t.clk_cfg = LEDC_AUTO_CLK;
  ledc_timer_config(&t);
  ledc_channel_config_t ch = {};
  ch.gpio_num = board::kLcdBacklight;
  ch.speed_mode = LEDC_LOW_SPEED_MODE;
  ch.channel = LEDC_CHANNEL_0;
  ch.timer_sel = LEDC_TIMER_0;
  ch.duty = 0;
  ledc_channel_config(&ch);

  spi_bus_config_t bus = {};
  bus.sclk_io_num = board::kLcdSck;
  bus.mosi_io_num = board::kLcdMosi;
  bus.miso_io_num = -1;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = board::kLcdWidth * kBufferLines * 2;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) {
    ESP_LOGE(TAG, "spi_bus_initialize failed");
    return false;
  }

  disp_ = lv_display_create(board::kLcdWidth, board::kLcdHeight);

  esp_lcd_panel_io_handle_t io = nullptr;
  esp_lcd_panel_io_spi_config_t io_cfg = {};
  io_cfg.dc_gpio_num = board::kLcdDc;
  io_cfg.cs_gpio_num = board::kLcdCs;
  io_cfg.pclk_hz = board::kLcdPixelClockHz;
  io_cfg.lcd_cmd_bits = 8;
  io_cfg.lcd_param_bits = 8;
  io_cfg.spi_mode = 0;
  io_cfg.trans_queue_depth = 10;
  io_cfg.on_color_trans_done = on_color_done;
  io_cfg.user_ctx = disp_;
  if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io) != ESP_OK) {
    ESP_LOGE(TAG, "panel io init failed");
    return false;
  }

  esp_lcd_panel_dev_config_t panel_cfg = {};
  panel_cfg.reset_gpio_num = board::kLcdRst;
  panel_cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  panel_cfg.bits_per_pixel = 16;
  if (esp_lcd_new_panel_st7789(io, &panel_cfg, &g_panel) != ESP_OK) {
    ESP_LOGE(TAG, "st7789 init failed");
    return false;
  }
  esp_lcd_panel_reset(g_panel);
  esp_lcd_panel_init(g_panel);
  esp_lcd_panel_invert_color(g_panel, board::kLcdInvertColors);
  esp_lcd_panel_set_gap(g_panel, board::kLcdOffsetX, board::kLcdOffsetY);
  esp_lcd_panel_disp_on_off(g_panel, true);

  const size_t bytes = board::kLcdWidth * kBufferLines * 2;
  void* b1 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  void* b2 = heap_caps_malloc(bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!b1 || !b2) {
    ESP_LOGE(TAG, "draw buffer allocation failed");
    return false;
  }
  lv_display_set_color_format(disp_, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp_, b1, b2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp_, flush);
  return true;
}

void Display::set_backlight(int percent) {
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, static_cast<uint32_t>(percent * 1023 / 100));
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

}  // namespace elma::esp
