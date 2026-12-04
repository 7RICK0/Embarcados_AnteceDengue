// AnteceDengue Station – ESP32 + FreeRTOS + MQTT
// Tasks: sensor -> queue -> mqtt (publish) ; rain (ISR + counting semaphore) ; actuator (LEDs)
// Protocolo: ver docs/PROTOCOLO_MQTT.md
// ATENÇÃO: PubSubClient publica apenas em QoS0 (assina em QoS0/1). Ver docs.
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <Preferences.h>   // guarda "ativa/desativada" na memória da placa (sobrevive a desligar)
#include <esp_task_wdt.h>
#include "driver/gpio.h"
#include "secrets.h"   // antes do config.h: pode definir MQTT_HOST (IP do broker na rede de casa)
#include "config.h"

#if defined(USE_DHT22) || defined(USE_DHT11)
  #include <DHT.h>
  #if defined(USE_DHT11)
    static DHT dht(PIN_DHT, DHT11);
  #else
    static DHT dht(PIN_DHT, DHT22);
  #endif
#elif defined(USE_HTU21D)
  #include <Wire.h>
  #include <Adafruit_HTU21DF.h>
  static Adafruit_HTU21DF htu;
#endif
#if defined(USE_DHT11)
  #define SENSOR_TH_NAME "dht11"
#elif defined(USE_DHT22)
  #define SENSOR_TH_NAME "dht22"
#elif defined(USE_HTU21D)
  #define SENSOR_TH_NAME "htu21d"
#else
  #define SENSOR_TH_NAME "th_simulado"
#endif
#if defined(USE_LCD)
  #include <Wire.h>
  #include <LiquidCrystal_I2C.h>
  static LiquidCrystal_I2C *lcd = nullptr;
#endif

// th_ok = sensor de T/UR respondeu; rain_ok = pluviômetro (potenciômetro) com leitura estável
struct Reading { uint32_t ts; float temp, hum, rain_mm; bool th_ok, rain_ok; };

static QueueHandle_t qReadings;
static SemaphoreHandle_t semRain;      // counting: 1 "give" por báscula
static SemaphoreHandle_t cfgMutex;
static volatile uint32_t rainTips = 0; // acumulado desde a última leitura
static volatile uint32_t lastTipMs = 0;
static volatile bool mqttUp = false;
static volatile bool netV6 = false;   // true = conexão com o broker está em IPv6 (vai na telemetria como "net")

struct Config {
  uint32_t interval_s = DEFAULT_INTERVAL_S;
  float rain_alert = DEFAULT_RAIN_ALERT;
  bool led = false;
  bool alert = false;
} cfg;

// Última leitura (para semáforo e tela), protegida por cfgMutex
static float lastTemp = NAN, lastHum = NAN, lastRain = 0;
static volatile bool lcdOk = false;    // tela encontrada no barramento I2C
static volatile bool rainOk = true;    // potenciômetro com leitura estável

// Estação ativa: liga desativada (não mede, não envia, tela "desativado", semáforo apagado)
// e é ativada pelo dashboard ({"ativo":true} no tópico cmd). Continua conectada para ouvir o comando.
// Depois de ligar, a placa volta como estava: se estava ativa quando perdeu energia, continua ativa.
// LIGA_ATIVA (config.h) só vale na primeira vez, com a memória vazia.
static volatile bool ativo = LIGA_ATIVA;
static Preferences prefs;
static volatile uint32_t ativadoEmMs = 0;   // para a tela mostrar "ativado" por alguns segundos

// Modo falha (igual semáforo de rua com defeito: amarelo piscando).
// Entra quando o sensor falha 3 leituras seguidas ou a task do sensor para de dar notícia.
static volatile uint32_t lastSensorOkMs = 0;
static volatile uint8_t sensorFails = 0;
static bool inFault(uint32_t interval_s) {
  if (sensorFails >= 3) return true;
  return millis() - lastSensorOkMs > (interval_s * 3 + 10) * 1000UL;   // sensor "sumiu" (task travada)
}

// Nível de risco local, calculado sem depender da rede: 0 baixo, 1 atenção, 2 alto
static int riskLevel(float t, float rain, bool rainAlert) {
  if (rainAlert || (!isnan(t) && t >= TEMP_ALERTA_C)) return 2;
  if (rain > 0 || (!isnan(t) && t >= TEMP_ATENCAO_C)) return 1;
  return 0;
}

static WiFiClient net;
static PubSubClient mqtt(net);
static String tTelemetry, tStatus, tCmd, tAck;

// ---------- Chuva: ISR -> semáforo contador -> task ----------
void IRAM_ATTR onRain() {
  uint32_t now = millis();
  if (now - lastTipMs < RAIN_DEBOUNCE_MS) return;
  lastTipMs = now;
  BaseType_t hp = pdFALSE;
  xSemaphoreGiveFromISR(semRain, &hp);
  if (hp) portYIELD_FROM_ISR();
}
void taskRain(void *) {
  for (;;) {
    if (xSemaphoreTake(semRain, portMAX_DELAY) == pdTRUE) {
      __atomic_fetch_add(&rainTips, 1, __ATOMIC_SEQ_CST);
    }
  }
}

// ---------- Sensor ----------
static bool readTH(float &t, float &h) {
#if defined(USE_DHT22) || defined(USE_DHT11)
  t = dht.readTemperature(); h = dht.readHumidity();
#elif defined(USE_HTU21D)
  t = htu.readTemperature(); h = htu.readHumidity();
#elif defined(USE_POT_SIM)
  int raw = analogRead(PIN_POT);   // deslizante da Wisdom simula T/UR enquanto não há sensor
  t = 20.0f + raw * 20.0f / 4095;  // 20–40 °C
  h = 40.0f + raw * 55.0f / 4095;  // 40–95 %
#else
  t = 25.0f; h = 60.0f;
#endif
  return !(isnan(t) || isnan(h));
}
#if defined(USE_POT_RAIN)
// Potenciômetro simula o pluviômetro: chuva do intervalo de 0 a POT_RAIN_MAX_MM.
// Média de 16 leituras e zona morta no início para "sem chuva" dar 0 de verdade.
// Fio solto no pino do ADC faz o valor pular sozinho: se as 16 leituras variam muito, marca "instável".
#define POT_SPREAD_MAX 600
static float potRainMm(bool &stable) {
  uint32_t soma = 0; int lo = 4095, hi = 0;
  for (int i = 0; i < 16; i++) {
    int v = analogRead(PIN_POT);
    soma += v; lo = min(lo, v); hi = max(hi, v);
    delayMicroseconds(500);
  }
  stable = (hi - lo) <= POT_SPREAD_MAX;
  int raw = soma / 16;
  if (raw < 100) return 0.0f;
  return (raw - 100) * POT_RAIN_MAX_MM / (4095 - 100);
}
#endif
static uint32_t nowEpoch() { time_t n = time(nullptr); return n > 1700000000 ? (uint32_t)n : 0; }

void taskSensor(void *) {
  esp_task_wdt_add(nullptr);
  for (;;) {
    if (!ativo) {                    // desativada: não lê nada e não conta como falha do sensor
      lastSensorOkMs = millis(); sensorFails = 0;
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(300));
      continue;
    }
    uint32_t iv;
    xSemaphoreTake(cfgMutex, portMAX_DELAY); iv = cfg.interval_s; xSemaphoreGive(cfgMutex);
    Reading r{};
    r.ts = nowEpoch();
    // Mesmo com o sensor falhando a leitura é enviada (T/UR = null + estado das peças),
    // para o dashboard mostrar "sensor não encontrado" em vez de simplesmente parar de receber dados.
    r.th_ok = readTH(r.temp, r.hum);
    uint32_t tips = __atomic_exchange_n(&rainTips, 0, __ATOMIC_SEQ_CST);
    r.rain_mm = tips * MM_PER_TIP;
    r.rain_ok = true;
#if defined(USE_POT_RAIN)
    r.rain_mm += potRainMm(r.rain_ok);
    if (!r.rain_ok) Serial.println("[pluviometro] leitura instavel (fio solto no potenciometro?)");
#endif
    rainOk = r.rain_ok;
    xSemaphoreTake(cfgMutex, portMAX_DELAY);
    cfg.alert = r.rain_mm >= cfg.rain_alert;
    lastRain = r.rain_mm;
    if (r.th_ok) { lastTemp = r.temp; lastHum = r.hum; }
    xSemaphoreGive(cfgMutex);
    if (r.th_ok) {
      lastSensorOkMs = millis(); sensorFails = 0;
    } else {
      if (sensorFails < 255) sensorFails++;
      Serial.printf("[sensor] leitura invalida (%u seguidas)\n", sensorFails);
    }
    if (xQueueSend(qReadings, &r, 0) != pdTRUE) {   // fila cheia: descarta a mais antiga
      Reading drop;
      xQueueReceive(qReadings, &drop, 0);
      xQueueSend(qReadings, &r, 0);
    }
    // dorme em fatias de 1 s: interval_s pode passar do watchdog (WDT_TIMEOUT_S)
    for (uint32_t s = 0; s < iv && ativo; s++) {
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(1000));
    }
    esp_task_wdt_reset();
  }
}

// ---------- MQTT ----------
static volatile uint32_t restartAtMs = 0;   // != 0: reiniciar a placa a partir deste instante
static void publishAck() {
  JsonDocument d;
  xSemaphoreTake(cfgMutex, portMAX_DELAY);
  d["interval_s"] = cfg.interval_s; d["rain_alert_mm"] = cfg.rain_alert; d["led"] = cfg.led;
  d["ativo"] = (bool)ativo;
  // limites de temperatura do semáforo: o servidor e o painel usam estes (um lugar só para mudar: config.h)
  d["temp_atencao_c"] = TEMP_ATENCAO_C; d["temp_alerta_c"] = TEMP_ALERTA_C;
  xSemaphoreGive(cfgMutex);
  char b[200];
  size_t n = serializeJson(d, b, sizeof b);
  mqtt.publish(tAck.c_str(), (const uint8_t *)b, n, false);
}
static void onMsg(char *topic, byte *payload, unsigned len) {
  // o broker amqtt às vezes entrega a mensagem retida de outro tópico (o "online" do status): só vale o tópico de comando
  if (strcmp(topic, tCmd.c_str()) != 0) return;
  JsonDocument d;
  if (deserializeJson(d, payload, len)) { Serial.println("[cmd] JSON invalido"); return; }
  xSemaphoreTake(cfgMutex, portMAX_DELAY);
  if (d["interval_s"].is<int>()) cfg.interval_s = constrain((int)d["interval_s"], 2, 3600);
  if (d["rain_alert_mm"].is<float>() || d["rain_alert_mm"].is<int>()) cfg.rain_alert = max(0.0f, d["rain_alert_mm"].as<float>());
  if (d["led"].is<bool>()) cfg.led = d["led"].as<bool>();
  if (d["ativo"].is<bool>()) {
    bool a = d["ativo"].as<bool>();
    if (a && !ativo) {               // começa do zero: sem valores antigos na tela
      lastTemp = NAN; lastHum = NAN; lastRain = 0; cfg.alert = false;
      lastSensorOkMs = millis(); sensorFails = 0;
      ativadoEmMs = millis();
    }
    if (a != ativo) prefs.putBool("ativo", a);   // grava só quando muda (poupa a memória flash)
    ativo = a;
    Serial.println(a ? "[cmd] estacao ativada" : "[cmd] estacao desativada");
  }
  xSemaphoreGive(cfgMutex);
  publishAck();
  // reinício remoto pelo dashboard: a task do MQTT avisa "offline" e reinicia (não dá para reiniciar dentro do callback)
  if (d["restart"].is<bool>() && d["restart"].as<bool>()) {
    Serial.println("[cmd] reinicio pedido pelo dashboard");
    restartAtMs = millis() + 500;
  }
}
// Redes Wi-Fi: a placa tenta uma de cada vez até conectar (WIFI_SSID2/3 opcionais no secrets.h)
struct WifiNet { const char *ssid, *pass; };
static const WifiNet WIFI_NETS[] = {
  {WIFI_SSID_USED, WIFI_PASS_USED},
#if !defined(WIFI_WOKWI) && defined(WIFI_SSID2)
  {WIFI_SSID2, WIFI_PASS2},
#endif
#if !defined(WIFI_WOKWI) && defined(WIFI_SSID3)
  {WIFI_SSID3, WIFI_PASS3},
#endif
};
static uint8_t wifiIdx = 0;
static uint8_t falhasServidor = 0;   // tentativas seguidas sem achar o broker na rede atual
static bool servidorTemV6 = false;   // o último aviso do servidor trouxe endereço IPv6

#if !defined(WIFI_WOKWI)
#include <WiFiUdp.h>
// Ouve o aviso "antecedengue-broker" que o backend manda pela rede e usa o IP de quem mandou.
// Assim a placa acha o PC em casa, no roteador do celular ou em outra rede sem regravar o firmware.
// O aviso pode trazer os IPv6 do PC: "antecedengue-broker 1883 fe80::1,2804::5" (v6 recebe essa lista).
static bool discoverBroker(IPAddress &ip, String &v6, uint32_t ms) {
  WiFiUDP udp;
  if (!udp.begin(BEACON_PORT)) return false;
  bool ok = false;
  for (uint32_t t0 = millis(); millis() - t0 < ms && !ok;) {
    if (udp.parsePacket() > 0) {
      char b[208] = {0};
      udp.read(b, sizeof b - 1);
      if (strncmp(b, "antecedengue-broker", 19) == 0) {
        ip = udp.remoteIP(); ok = true;
        const char *sp = strchr(b + 20, ' ');   // depois da porta vem a lista de IPv6 (opcional)
        v6 = sp ? String(sp + 1) : String();
        v6.trim();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_task_wdt_reset();
  }
  udp.stop();
  return ok;
}
#endif

static bool connectMqtt() {
  String cid = String("antece-") + STATION_ID + "-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  bool ok = strlen(MQTT_USER)
    ? mqtt.connect(cid.c_str(), MQTT_USER, MQTT_PASS, tStatus.c_str(), 1, true, "offline")
    : mqtt.connect(cid.c_str(), nullptr, nullptr, tStatus.c_str(), 1, true, "offline");
  if (ok) {
    mqtt.publish(tStatus.c_str(), "online", true);
    mqtt.subscribe(tCmd.c_str(), 1);
    publishAck();   // backend aprende o limiar efetivo da placa (que volta ao padrão após reboot)
  }
  return ok;
}
void taskMqtt(void *) {
  esp_task_wdt_add(nullptr);
  uint32_t backoff = 1000;
  for (;;) {
    esp_task_wdt_reset();
    if (WiFi.status() != WL_CONNECTED) {
      mqttUp = false;
#if defined(USE_IPV6) && ESP_ARDUINO_VERSION_MAJOR < 3
      WiFi.enableIpV6();   // core 2.x: a placa ganha IPv6, mas o WiFiClient só conecta em IPv4
#endif
      const WifiNet &wn = WIFI_NETS[wifiIdx];
      Serial.printf("[wifi] tentando \"%s\"\n", wn.ssid);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
      // core 3.x: a tentativa anterior continua sozinha ("sta is connecting") e a rede nova nem é tentada;
      // desligar e religar o rádio encerra a tentativa antiga de verdade
      WiFi.disconnect(true);
      vTaskDelay(pdMS_TO_TICKS(500));
      WiFi.mode(WIFI_STA);
#if defined(USE_IPV6)
      WiFi.enableIPv6();   // core 3.x (env devkit_ipv6): o cliente MQTT também conecta em endereço IPv6
#endif
#else
      WiFi.disconnect();
      vTaskDelay(pdMS_TO_TICKS(500));
#endif
      WiFi.begin(wn.ssid, wn.pass);
      for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) { vTaskDelay(pdMS_TO_TICKS(500)); esp_task_wdt_reset(); }
      if (WiFi.status() == WL_CONNECTED) {
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        Serial.printf("[wifi] conectado em \"%s\", IP ", wn.ssid);
        Serial.println(WiFi.localIP());
#if defined(USE_IPV6)
#if ESP_ARDUINO_VERSION_MAJOR >= 3
        for (int i = 0; i < 10 && WiFi.linkLocalIPv6() == IN6ADDR_ANY; i++) vTaskDelay(pdMS_TO_TICKS(300));
        Serial.print("[ipv6] link-local "); Serial.println(WiFi.linkLocalIPv6());
        Serial.print("[ipv6] global     "); Serial.println(WiFi.globalIPv6());
#else
        Serial.print("[ipv6] "); Serial.println(WiFi.localIPv6());   // confirma que o IPv6 subiu
#endif
#endif
      } else {
        Serial.printf("[wifi] \"%s\" nao conectou\n", wn.ssid);
        WiFi.disconnect();
        wifiIdx = (wifiIdx + 1) % (sizeof WIFI_NETS / sizeof WIFI_NETS[0]);   // próxima rede da lista
        vTaskDelay(pdMS_TO_TICKS(backoff));
        backoff = min<uint32_t>(backoff * 2, 15000);
        continue;
      }
    }
    if (!mqtt.connected()) {
      mqttUp = false;
#if !defined(WIFI_WOKWI)
      static IPAddress brokerIp;
      String v6;
      bool okV6 = false;
      if (discoverBroker(brokerIp, v6, 3000)) {
        Serial.print("[mqtt] servidor achado na rede em "); Serial.println(brokerIp);
        servidorTemV6 = v6.length() > 0;
#if defined(USE_IPV6) && ESP_ARDUINO_VERSION_MAJOR >= 3
        // IPv6 primeiro (obrigatório no projeto); se nenhum endereço responder, segue em IPv4
        for (int a = 0; v6.length() && !okV6 && a < 3; a++) {
          int c = v6.indexOf(',');
          String s6 = c < 0 ? v6 : v6.substring(0, c);
          v6 = c < 0 ? String() : v6.substring(c + 1);
          IPAddress ip6;
          if (!ip6.fromString(s6.c_str()) || ip6.type() != IPv6) continue;
          if (s6.startsWith("fe80") || s6.startsWith("FE80")) {
            // endereço local (fe80::) precisa dizer por qual placa de rede sair: usa a "zona" do próprio IPv6 local da placa
            uint8_t b6[16];
            for (int i = 0; i < 16; i++) b6[i] = ip6[i];
            ip6 = IPAddress(IPv6, b6, WiFi.linkLocalIPv6().zone());
          }
          Serial.printf("[mqtt] tentando IPv6 %s (zona %u)\n", s6.c_str(), ip6.zone());
          esp_task_wdt_reset();
          mqtt.setServer(ip6, MQTT_PORT);
          okV6 = connectMqtt();
          esp_task_wdt_reset();
        }
#endif
        if (!okV6) mqtt.setServer(brokerIp, MQTT_PORT);
      } else {
        mqtt.setServer(MQTT_HOST, MQTT_PORT);
        Serial.println("[mqtt] nenhum aviso do servidor; usando MQTT_HOST " MQTT_HOST);
      }
      netV6 = okV6;
      if (okV6 || connectMqtt()) {
#else
      if (connectMqtt()) {
#endif
        backoff = 1000;
        Serial.println(netV6 ? "[mqtt] conectado por IPv6" : "[mqtt] conectado por IPv4");
        falhasServidor = 0;
      } else {
        Serial.printf("[mqtt] falhou rc=%d\n", mqtt.state());
        // Wi-Fi conectado, mas o notebook não está nesta rede (ex.: Wi-Fi de casa ao alcance na apresentação):
        // depois de 3 falhas seguidas, passa para a próxima rede da lista
        const uint8_t nRedes = sizeof WIFI_NETS / sizeof WIFI_NETS[0];
        if (nRedes > 1 && ++falhasServidor >= 3) {
          falhasServidor = 0;
          wifiIdx = (wifiIdx + 1) % nRedes;
          Serial.printf("[wifi] servidor nao encontrado nesta rede; trocando para \"%s\"\n", WIFI_NETS[wifiIdx].ssid);
          WiFi.disconnect();
          vTaskDelay(pdMS_TO_TICKS(500));
          continue;
        }
        vTaskDelay(pdMS_TO_TICKS(backoff));
        backoff = min<uint32_t>(backoff * 2, 15000);
        continue;
      }
    }
    mqttUp = true;
#if defined(USE_IPV6) && ESP_ARDUINO_VERSION_MAJOR >= 3 && !defined(WIFI_WOKWI)
    // Caiu para IPv4 numa reconexão, mas o servidor tem IPv6: a cada 2 min desconecta e tenta o IPv6 de novo
    // (as leituras esperam na fila; se o IPv6 falhar outra vez, volta para o IPv4 na hora)
    static uint32_t emIPv4Desde = 0;
    if (netV6 || !servidorTemV6) emIPv4Desde = millis();
    else if (millis() - emIPv4Desde > 120000UL) {
      Serial.println("[mqtt] em IPv4 ha 2 min; tentando voltar para o IPv6");
      emIPv4Desde = millis();
      mqtt.disconnect();
      continue;
    }
#endif
    mqtt.loop();
    if (restartAtMs && (int32_t)(millis() - restartAtMs) >= 0) {
      mqtt.publish(tStatus.c_str(), "offline", true);   // saída limpa: o LWT não dispara, então avisa à mão
      mqtt.disconnect();
      vTaskDelay(pdMS_TO_TICKS(200));
      ESP.restart();
    }
    Reading r;
    while (mqtt.connected() && xQueueReceive(qReadings, &r, 0) == pdTRUE) {
      JsonDocument d;
      d["station_id"] = STATION_ID;
      d["timestamp"] = r.ts;
      d["latitude"] = STATION_LAT;
      d["longitude"] = STATION_LON;
      if (r.th_ok) {
        d["temperature_c"] = serialized(String(r.temp, 2));
        d["relative_humidity"] = serialized(String(r.hum, 1));
      } else {
        d["temperature_c"] = nullptr;
        d["relative_humidity"] = nullptr;
      }
      d["rainfall_mm"] = serialized(String(r.rain_mm, 2));
      d["battery_voltage"] = nullptr;   // sem ADC de bateria ainda
      // estado de cada peça: "ok", "erro" (não respondeu), "instavel" ou "ausente" (não encontrada)
      JsonObject sn = d["sensors"].to<JsonObject>();
      sn[SENSOR_TH_NAME] = r.th_ok ? "ok" : "erro";
#if defined(USE_POT_RAIN)
      sn["pluviometro"] = r.rain_ok ? "ok" : "instavel";
#endif
#if defined(USE_LCD)
      sn["lcd"] = lcdOk ? "ok" : "ausente";
#endif
      uint32_t ivNow;
      xSemaphoreTake(cfgMutex, portMAX_DELAY); ivNow = cfg.interval_s; xSemaphoreGive(cfgMutex);
      d["fault"] = inFault(ivNow);
      d["uptime_s"] = millis() / 1000;
      d["net"] = netV6 ? "IPv6" : "IPv4";   // versão de IP da conexão placa -> broker (o painel mostra)
      char b[448];
      size_t n = serializeJson(d, b, sizeof b);
      if (!mqtt.publish(tTelemetry.c_str(), (const uint8_t *)b, n)) {
        xQueueSendToFront(qReadings, &r, 0);   // devolve p/ reenviar
        break;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// ---------- Atuadores ----------
void taskActuator(void *) {
  esp_task_wdt_add(nullptr);   // se esta task travar, o watchdog reinicia a placa (e o boot avisa piscando)
  bool blink = false, wasFault = false;
  for (;;) {
    esp_task_wdt_reset();
    bool alert, led; float t, rain; uint32_t iv;
    xSemaphoreTake(cfgMutex, portMAX_DELAY);
    alert = cfg.alert; led = cfg.led; t = lastTemp; rain = lastRain; iv = cfg.interval_s;
    xSemaphoreGive(cfgMutex);
    bool fault = inFault(iv);
    if (fault != wasFault) {
      Serial.println(fault ? "[falha] sensor sem resposta: semaforo em amarelo piscando"
                           : "[falha] resolvida: semaforo normal");
      wasFault = fault;
    }
#if PIN_LED_ALERT >= 0
    digitalWrite(PIN_LED_ALERT, (alert || led) ? HIGH : LOW);
#else
    (void)led;
#endif
    blink = !blink;
    digitalWrite(PIN_LED_LINK, mqttUp ? HIGH : blink);   // fixo = MQTT ok; piscando = sem conexão
#if defined(USE_SEMAFORO)
    if (!ativo) {                                  // desativada: semáforo apagado
      digitalWrite(PIN_SEM_VERDE, LOW);
      digitalWrite(PIN_SEM_AMARELO, LOW);
      digitalWrite(PIN_SEM_VERMELHO, LOW);
    } else if (fault) {                            // modo falha: só o amarelo, piscando
      digitalWrite(PIN_SEM_VERDE, LOW);
      digitalWrite(PIN_SEM_VERMELHO, LOW);
      digitalWrite(PIN_SEM_AMARELO, blink ? HIGH : LOW);
    } else {
      int risk = riskLevel(t, rain, alert);
      digitalWrite(PIN_SEM_VERDE,    risk == 0 ? HIGH : LOW);
      digitalWrite(PIN_SEM_AMARELO,  risk == 1 ? HIGH : LOW);
      digitalWrite(PIN_SEM_VERMELHO, risk == 2 ? HIGH : LOW);
    }
#else
    (void)t; (void)rain; (void)fault;
#endif
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

// ---------- Tela LCD 16x2 (I2C) ----------
#if defined(USE_LCD)
static void lcdInit() {
  Wire.begin(PIN_SDA, PIN_SCL);
  uint8_t addr = 0;
  for (uint8_t a = 1; a < 127; a++) {        // varre o barramento (PCF8574: 0x20–0x27, PCF8574A: 0x38–0x3F)
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf("[i2c] dispositivo em 0x%02X\n", a);
      if (!addr) addr = a;
    }
  }
  if (!addr) { Serial.println("[lcd] nao encontrado (confira SDA, SCL, VCC no VIN e GND; pinos em schematics/LIGACOES.md)"); return; }
  Serial.printf("[lcd] encontrado em 0x%02X\n", addr);
  lcd = new LiquidCrystal_I2C(addr, 16, 2);
  lcdOk = true;
  lcd->init(); lcd->backlight();
  lcd->setCursor(0, 0); lcd->print("AnteceDengue");
  lcd->setCursor(0, 1); lcd->print("Estacao " STATION_ID);
}
void taskDisplay(void *) {
  static const char *RISK[] = {"BAIXO", "ATENC", "ALTO"};
  vTaskDelay(pdMS_TO_TICKS(2000));            // deixa a tela de abertura visível
  for (;;) {
    float t, h, rain; bool alert; uint32_t iv;
    xSemaphoreTake(cfgMutex, portMAX_DELAY);
    t = lastTemp; h = lastHum; rain = lastRain; alert = cfg.alert; iv = cfg.interval_s;
    xSemaphoreGive(cfgMutex);
    char l1[17], l2[17];
    char net = mqttUp ? (netV6 ? '6' : '*') : ' ';   // na tela: '*' conectado em IPv4, '6' em IPv6
    if (!ativo || (ativadoEmMs && millis() - ativadoEmMs < 2500)) {
      snprintf(l1, sizeof l1, "  AnteceDengue  ");
      snprintf(l2, sizeof l2, ativo ? "    ativado    %c" : "   desativado  %c", net);
      lcd->setCursor(0, 0); lcd->print(l1);
      lcd->setCursor(0, 1); lcd->print(l2);
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    if (inFault(iv)) snprintf(l1, sizeof l1, "Sensor n/ achado");
    else if (isnan(t)) snprintf(l1, sizeof l1, "Lendo sensor... ");
    else          snprintf(l1, sizeof l1, "%4.1fC  UR %3.0f%%  ", t, h);
    if (inFault(iv)) snprintf(l2, sizeof l2, "ERRO: %-9s%c", SENSOR_TH_NAME, mqttUp ? '*' : ' ');
    else if (!rainOk) snprintf(l2, sizeof l2, "ERRO: CHUVA    %c", mqttUp ? '*' : ' ');
    else snprintf(l2, sizeof l2, "Ch%4.1fmm %-5s%c", rain, RISK[riskLevel(t, rain, alert)], mqttUp ? '*' : ' ');
    lcd->setCursor(0, 0); lcd->print(l1);
    lcd->setCursor(0, 1); lcd->print(l2);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
#endif

void setup() {
  Serial.begin(115200);
  prefs.begin("antecedengue", false);
  ativo = prefs.getBool("ativo", LIGA_ATIVA);
  if (ativo) ativadoEmMs = millis();
#if PIN_3V3_AUX >= 0
  pinMode(PIN_3V3_AUX, OUTPUT);
  digitalWrite(PIN_3V3_AUX, HIGH);   // alimenta DHT11 e potenciômetro pelo trilho +
#endif
#if PIN_LED_ALERT >= 0
  pinMode(PIN_LED_ALERT, OUTPUT);
#endif
  pinMode(PIN_LED_LINK, OUTPUT);
#if PIN_RAIN != PIN_3V3_AUX   // no devkit o GPIO27 é a "tomada" de 3,3 V dos sensores, não o botão de chuva
  pinMode(PIN_RAIN, INPUT_PULLUP);
#endif
#if defined(USE_SEMAFORO)
  pinMode(PIN_SEM_VERDE, OUTPUT); pinMode(PIN_SEM_AMARELO, OUTPUT); pinMode(PIN_SEM_VERMELHO, OUTPUT);
  // semáforo (3 LEDs comuns, um por pino): força máxima do pino para dar mais brilho
  for (int p : {PIN_SEM_VERDE, PIN_SEM_AMARELO, PIN_SEM_VERMELHO}) gpio_set_drive_capability((gpio_num_t)p, GPIO_DRIVE_CAP_3);
  // teste das lâmpadas no boot: cada LED acende por 0,5 s (confere a montagem)
  for (int p : {PIN_SEM_VERDE, PIN_SEM_AMARELO, PIN_SEM_VERMELHO, PIN_LED_ALERT}) {
    if (p < 0) continue;
    digitalWrite(p, HIGH); delay(500); digitalWrite(p, LOW);
  }
  Serial.println("[boot] teste dos LEDs: verde, amarelo, vermelho");
  // reiniciou por travamento, erro ou queda de energia? avisa piscando o amarelo rápido 6 vezes
  esp_reset_reason_t why = esp_reset_reason();
  if (why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT ||
      why == ESP_RST_WDT || why == ESP_RST_BROWNOUT) {
    Serial.printf("[boot] a placa reiniciou por falha (codigo %d: travou, deu erro ou faltou energia)\n", (int)why);
    for (int i = 0; i < 6; i++) { digitalWrite(PIN_SEM_AMARELO, HIGH); delay(120); digitalWrite(PIN_SEM_AMARELO, LOW); delay(120); }
  }
#endif
  lastSensorOkMs = millis();   // dá um tempo para o sensor responder antes de acusar falha
#if defined(USE_LCD)
  lcdInit();
#endif
#if defined(USE_DHT22) || defined(USE_DHT11)
  dht.begin();
#elif defined(USE_HTU21D)
  Wire.begin(PIN_SDA, PIN_SCL);
  if (!htu.begin()) Serial.println("[htu21d] nao encontrado");
#endif
  String base = String(TOPIC_ROOT) + STATION_ID + "/";
  tTelemetry = base + "telemetry"; tStatus = base + "status"; tCmd = base + "cmd"; tAck = base + "ack";
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMsg);
  mqtt.setBufferSize(640);
  mqtt.setKeepAlive(15);

  qReadings = xQueueCreate(QUEUE_LEN, sizeof(Reading));
  semRain = xSemaphoreCreateCounting(100, 0);
  cfgMutex = xSemaphoreCreateMutex();
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  // core 3.x já inicia o watchdog; só troca o tempo e liga o reinício em caso de travamento
  esp_task_wdt_config_t wdt = {.timeout_ms = WDT_TIMEOUT_S * 1000, .idle_core_mask = 0, .trigger_panic = true};
  esp_task_wdt_reconfigure(&wdt);
#else
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
#endif
#if PIN_RAIN != PIN_3V3_AUX
  attachInterrupt(digitalPinToInterrupt(PIN_RAIN), onRain, FALLING);
#endif

  xTaskCreate(taskRain, "rain", 2048, nullptr, 3, nullptr);
  xTaskCreate(taskSensor, "sensor", 4096, nullptr, 2, nullptr);
  xTaskCreate(taskMqtt, "mqtt", 8192, nullptr, 2, nullptr);
  xTaskCreate(taskActuator, "act", 2048, nullptr, 1, nullptr);
#if defined(USE_LCD)
  if (lcd) xTaskCreate(taskDisplay, "lcd", 3072, nullptr, 1, nullptr);
#endif
}
void loop() { vTaskDelay(portMAX_DELAY); }
