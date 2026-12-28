#pragma once

namespace axlora::variant {

// RAK3112 radio wiring, as used by Meshtastic's rak3112 environment.
static constexpr int PIN_SPI_SCK = 5;
static constexpr int PIN_SPI_MISO = 3;
static constexpr int PIN_SPI_MOSI = 6;
static constexpr int PIN_RADIO_CS = 7;
static constexpr int PIN_RADIO_DIO1 = 47;
static constexpr int PIN_RADIO_BUSY = 48;
static constexpr int PIN_RADIO_RST = 8;
static constexpr int PIN_RADIO_DIO2 = -1;
static constexpr int PIN_RADIO_RXEN = -1;
static constexpr int PIN_RADIO_TXEN = -1;

static constexpr int PIN_LED_TX = 46;
static constexpr int PIN_LED_RX = -1;
static constexpr int PIN_WISBLOCK_POWER = 14;
static constexpr int PIN_WISBLOCK_SDA = 9;
static constexpr int PIN_WISBLOCK_SCL = 40;
static constexpr int PIN_BATTERY_ADC = -1;
static constexpr int PIN_OLED_SDA = -1;
static constexpr int PIN_OLED_SCL = -1;
static constexpr int PIN_OLED_RST = -1;
static constexpr int PIN_OLED_VEXT = -1;
static constexpr int PIN_GPS_RX = -1;
static constexpr int PIN_GPS_TX = -1;
static constexpr int PIN_DS18B20_ONEWIRE = -1;
static constexpr int PIN_AM2302_DATA = -1;
static constexpr int PIN_UART_RTS = -1;
static constexpr int PIN_UART_CTS = -1;

}
