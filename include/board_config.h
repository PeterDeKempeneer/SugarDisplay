#pragma once

#include <Arduino.h>

// Logical Landscape UI dimensions (SugarPixel layout)
#define UI_WIDTH   480
#define UI_HEIGHT  320

// Native physical panel dimensions
#define PANEL_NATIVE_W 320
#define PANEL_NATIVE_H 480

#if defined(BOARD_JC3248W535)
// ============================================================================
// Guition / Jingcai JC3248W535C (ESP32-S3 N16R8, 3.5" 320x480 IPS Capacitive)
// ============================================================================
#define BOARD_NAME         "JC3248W535 (AXS15231B QSPI)"

// QSPI Display pins (AXS15231B)
#define LCD_CS_PIN         45
#define LCD_SCK_PIN        47
#define LCD_D0_PIN         21
#define LCD_D1_PIN         48
#define LCD_D2_PIN         40
#define LCD_D3_PIN         39
#define LCD_RST_PIN        -1
#define LCD_BL_PIN         1
#define LCD_BL_ACTIVE_HIGH 1

// Capacitive Touch pins (AXS15231B over I2C)
#define TOUCH_SDA_PIN      4
#define TOUCH_SCL_PIN      8
#define TOUCH_INT_PIN      3
#define TOUCH_RST_PIN      -1
#define TOUCH_I2C_ADDR     0x3B
#define TOUCH_I2C_FREQ     400000

// Onboard I2S Audio Amplifier (NS4168 / MAX98357 compatible)
#define HAS_I2S_AUDIO      1
#define I2S_BCLK_PIN       42
#define I2S_LRC_PIN        2
#define I2S_DOUT_PIN       41

#elif defined(BOARD_ST7796_SPI)
// ============================================================================
// Generic ESP32-S3 3.5" ST7796 (SPI) + FT6336U (I2C)
// Adjust pins below to match your schematic if using an SPI ST7796 board
// ============================================================================
#define BOARD_NAME         "ESP32-S3 3.5\" (ST7796 SPI)"

#define LCD_CS_PIN         10
#define LCD_DC_PIN         9
#define LCD_RST_PIN        14
#define LCD_SCK_PIN        12
#define LCD_MOSI_PIN       11
#define LCD_MISO_PIN       13
#define LCD_BL_PIN         38
#define LCD_BL_ACTIVE_HIGH 1

#define TOUCH_SDA_PIN      8
#define TOUCH_SCL_PIN      18
#define TOUCH_INT_PIN      16
#define TOUCH_RST_PIN      -1
#define TOUCH_I2C_ADDR     0x38
#define TOUCH_I2C_FREQ     400000

#define HAS_I2S_AUDIO      0

#else
#error "No board profile defined! Define BOARD_JC3248W535 or BOARD_ST7796_SPI in platformio.ini"
#endif

// Default Nightscout URL (leave empty to configure via Captive Portal / Web UI)
#define DEFAULT_NIGHTSCOUT_URL ""

// Default Timezone (UTC; change to your local timezone in the Web UI)
#define DEFAULT_TZ_POSIX       "UTC0"
