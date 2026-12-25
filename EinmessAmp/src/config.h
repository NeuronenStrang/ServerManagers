// Verdrahtung und Grundeinstellungen. Bei anderer Verkabelung nur hier ändern.
#pragma once

#define FW_VERSION "1.1.0"

// ES8388-Audiocodec an der Stiftleiste des T-Display S3
#define PIN_I2C_SDA 18
#define PIN_I2C_SCL 17
#define PIN_I2S_MCLK 1
#define PIN_I2S_BCLK 11
#define PIN_I2S_LRCK 12
#define PIN_I2S_DOUT 13   // LilyGo -> Codec (Beschriftung dort: DIN / DSDIN / SDIN)
#define PIN_I2S_DIN 10    // Codec -> LilyGo (Beschriftung dort: DOUT / ASDOUT)

// Eingänge am Codec: Mikrofon an LIN1, Musik (AUX) an LIN2/RIN2
#define MIC_PGA_DB 24     // Mikrofonverstärkung im Codec, 0..24 in 3er-Schritten
#define AUX_PGA_DB 0

// Fest auf dem T-Display S3 verbaut
#define PIN_BTN_BOOT 0
#define PIN_BTN_KEY 14
#define PIN_LCD_POWER 15
#define PIN_LCD_LIGHT 38

// Lautstärke in dB unter Vollaussteuerung
#define VOLUME_MIN -60
#define VOLUME_MAX 0
#define VOLUME_BOOT_MAX -30   // nach dem Einschalten nie lauter als das

// Messton: beginnt leise und wird nur so laut wie nötig
#define MEASURE_START_DB -46
#define MEASURE_MAX_DB -12
