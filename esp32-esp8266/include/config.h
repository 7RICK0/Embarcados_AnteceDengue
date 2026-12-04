#pragma once
// ---- identificacao / mqtt ----
#define STATION_ID   "rec01"
#define STATION_LAT  -8.0476f
#define STATION_LON  -34.8770f
// wokwi nao alcanca localhost: use broker publico (troque STATION_ID por algo unico p/ nao colidir).
#ifdef WIFI_WOKWI
  #define MQTT_HOST "broker.hivemq.com"
  #define WIFI_SSID_USED "Wokwi-GUEST"
  #define WIFI_PASS_USED ""
#else
  #ifndef MQTT_HOST
    #define MQTT_HOST "192.168.0.10" // ip do pc com o broker; troque no secrets.h (MQTT_HOST) sem mexer aqui
  #endif
  #define WIFI_SSID_USED WIFI_SSID
  #define WIFI_PASS_USED WIFI_PASS
#endif
#define MQTT_PORT 1883
// a placa acha o servidor sozinha: o backend avisa na rede local (udp) onde esta o broker.
// se ninguem avisar em alguns segundos, usa o MQTT_HOST acima.
#define BEACON_PORT 47474
// 1 = comeca medindo ao ligar; 0 = comeca "desativada" e espera o botao do dashboard (env devkit)
#ifndef LIGA_ATIVA
  #define LIGA_ATIVA 1
#endif
// ipv6 (obrigatorio no projeto, so na placa real; o wokwi nao simula ipv6).
// MQTT_HOST pode ser o ipv6 do broker (ex.: "fd00::10") ou um nome com registro aaaa.
// so o env devkit_ipv6 (arduino-esp32 3.x) conecta o mqtt por ipv6; validado em 03/12
#ifndef WIFI_WOKWI
  #define USE_IPV6 1
#endif
#define TOPIC_ROOT "antecedengue/v1/"

// ---- pinos (padrao = wokwi; o env devkit troca pelos flags do platformio.ini) ----
#ifndef PIN_LED_ALERT
  #define PIN_LED_ALERT 4    // -1 = sem led de alerta (env devkit usa so o semaforo)
#endif
#ifndef PIN_LED_LINK
  #define PIN_LED_LINK 18    // no esp32 devkit o env devkit troca para gpio2 (led azul da placa)
#endif
#define PIN_RAIN      27     // pluviometro (reed) ou botao da placa simulando bascula
#define PIN_DHT       32     // wokwi (dht22) e devkit (dht11)
#ifndef PIN_POT
  #define PIN_POT     34     // potenciometro que simula a chuva (env devkit)
#endif
// semaforo de risco (3 leds na protoboard, um resistor cada) - env devkit
#define PIN_SEM_VERDE    26
#define PIN_SEM_AMARELO  25
#define PIN_SEM_VERMELHO 33
// tela lcd 16x2 com modulo i2c (sda 21, scl 22); endereco detectado no boot (0x27 ou 0x3f)
#ifndef PIN_SDA
  #define PIN_SDA     21     // i2c padrao; no env devkit vai para gpio13 (a placa larga so deixa livre o lado do vin)
#endif
#ifndef PIN_SCL
  #define PIN_SCL     22     // no env devkit vai para gpio14
#endif
// pino usado como saida de 3,3 v para o dht11 e o potenciometro (o 3v3 da placa fica sem acesso)
#ifndef PIN_3V3_AUX
  #define PIN_3V3_AUX -1
#endif

// ---- parametros ----
#define DEFAULT_INTERVAL_S   10
#define DEFAULT_RAIN_ALERT   10.0f
#define MM_PER_TIP           0.2f   // mm por bascula do pluviometro (so no wokwi; o devkit usa o potenciometro)
#define POT_RAIN_MAX_MM      20.0f  // env devkit: potenciometro no maximo = 20 mm no intervalo
#define RAIN_DEBOUNCE_MS     50
#define QUEUE_LEN            30     // buffer offline (~5 min a 10 s)
#define WDT_TIMEOUT_S        30
// limites do semaforo; vao no ack e o servidor e o painel usam os mesmos
#define TEMP_ATENCAO_C       32.0f
#define TEMP_ALERTA_C        35.0f
