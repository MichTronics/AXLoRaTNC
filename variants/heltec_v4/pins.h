#pragma once

namespace axlora::variant {

static constexpr int PIN_SPI_SCK = 9;
static constexpr int PIN_SPI_MISO = 11;
static constexpr int PIN_SPI_MOSI = 10;
static constexpr int PIN_RADIO_CS = 8;
static constexpr int PIN_RADIO_DIO1 = 14;
static constexpr int PIN_RADIO_BUSY = 13;
static constexpr int PIN_RADIO_RST = 12;
static constexpr int PIN_RADIO_DIO2 = -1;
static constexpr int PIN_RADIO_RXEN = -1;
static constexpr int PIN_RADIO_TXEN = -1;

// GPIO2 identifies the RF front end before it becomes the enable output.
static constexpr int PIN_FEM_POWER = 7;
static constexpr int PIN_FEM_ENABLE = 2;
static constexpr int PIN_GC1109_CPS = 46;  // V4.2
static constexpr int PIN_KCT8103L_CTX = 5; // V4.3

static constexpr int PIN_LED_TX = 35;
static constexpr int PIN_LED_RX = -1;
static constexpr int PIN_BATTERY_ADC = 1;

static constexpr int PIN_OLED_SDA  = 17;
static constexpr int PIN_OLED_SCL  = 18;
static constexpr int PIN_OLED_RST  = 21;
static constexpr int PIN_OLED_VEXT = 36;   // LOW = on
static constexpr int PIN_GPS_RX = -1;
static constexpr int PIN_GPS_TX = -1;
static constexpr int PIN_DS18B20_ONEWIRE = -1;
static constexpr int PIN_AM2302_DATA = -1;

// UART hardware flow control (-1 = disabled)
static constexpr int PIN_UART_RTS = -1;
static constexpr int PIN_UART_CTS = -1;

}
