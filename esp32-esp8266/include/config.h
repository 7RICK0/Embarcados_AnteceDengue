#pragma once
// ---- Identificação / MQTT ----
#define STATION_ID   "rec01"
#define STATION_LAT  -8.0476f
#define STATION_LON  -34.8770f
// Wokwi não alcança localhost: use broker público (troque STATION_ID por algo único p/ não colidir).
#ifdef WIFI_WOKWI
  #define MQTT_HOST "broker.hivemq.com"
  #define WIFI_SSID_USED "Wokwi-GUEST"
  #define WIFI_PASS_USED ""
#else
  #ifndef MQTT_HOST
    #define MQTT_HOST "192.168.0.10" // IP do PC com o broker; troque no secrets.h (MQTT_HOST) sem mexer aqui
  #endif
  #define WIFI_SSID_USED WIFI_SSID
  #define WIFI_PASS_USED WIFI_PASS
#endif
#define MQTT_PORT 1883
// A placa acha o servidor sozinha: o backend avisa na rede local (UDP) onde está o broker.
// Se ninguém avisar em alguns segundos, usa o MQTT_HOST acima.
#define BEACON_PORT 47474
// 1 = começa medindo ao ligar; 0 = começa "desativada" e espera o botão do dashboard (env devkit)
#ifndef LIGA_ATIVA
  #define LIGA_ATIVA 1
#endif
// IPv6 (obrigatório no projeto, só na placa real; o Wokwi não simula IPv6).
// MQTT_HOST pode ser o IPv6 do broker (ex.: "fd00::10") ou um nome com registro AAAA.
// SPIKE: depende da versão do arduino-esp32 resolver/conectar em IPv6 com o PubSubClient. Validar na Wisdom.
#ifndef WIFI_WOKWI
  #define USE_IPV6 1
#endif
#define TOPIC_ROOT "antecedengue/v1/"

// ---- Pinos (mesmo mapeamento no Wokwi e na Wisdom: LED alerta GPIO4, LED/azul GPIO18, botão GPIO27) ----
#ifndef PIN_LED_ALERT
  #define PIN_LED_ALERT 4    // -1 = sem LED de alerta (env devkit usa só o semáforo)
#endif
#ifndef PIN_LED_LINK
  #define PIN_LED_LINK 18    // no ESP32 DevKit o env devkit troca para GPIO2 (LED azul da placa)
#endif
#define PIN_RAIN      27     // pluviômetro (reed) ou botão da placa simulando báscula
#define PIN_DHT       32     // Wokwi (DHT22) e DevKit (DHT11)
#ifndef PIN_POT
  #define PIN_POT     39     // deslizante da Wisdom (env wisdom_pot); no DevKit o env troca para GPIO34
#endif
// Semáforo de risco (3 LEDs na protoboard, um resistor cada) – env devkit
#define PIN_SEM_VERDE    26
#define PIN_SEM_AMARELO  25
#define PIN_SEM_VERMELHO 33
// Tela LCD 16x2 com módulo I2C (SDA 21, SCL 22); endereço detectado no boot (0x27 ou 0x3F)
#ifndef PIN_SDA
  #define PIN_SDA     21     // I2C padrão; no env devkit vai para GPIO13 (a placa larga só deixa livre o lado do VIN)
#endif
#ifndef PIN_SCL
  #define PIN_SCL     22     // no env devkit vai para GPIO14
#endif
// Pino usado como "tomada" de 3,3 V (DHT11 e potenciômetro, poucos mA) quando o pino 3V3 da placa fica sem acesso
#ifndef PIN_3V3_AUX
  #define PIN_3V3_AUX -1
#endif

// ---- Parâmetros ----
#define DEFAULT_INTERVAL_S   10
#define DEFAULT_RAIN_ALERT   10.0f
#define MM_PER_TIP           0.2f   // PLACEHOLDER: calibrar com volume conhecido
#define POT_RAIN_MAX_MM      20.0f  // env devkit: potenciômetro no máximo = 20 mm no intervalo
#define RAIN_DEBOUNCE_MS     50
#define QUEUE_LEN            30     // buffer offline (~5 min a 10 s)
#define WDT_TIMEOUT_S        30
// Limiares do semáforo. Valem para tudo: a placa manda no "ack" e o servidor e o painel passam a usar os mesmos
#define TEMP_ATENCAO_C       32.0f
#define TEMP_ALERTA_C        35.0f
