// Copie para secrets.h (ignorado pelo git) e preencha.
#pragma once
// Redes Wi-Fi: a placa tenta uma de cada vez até conectar (o nome diferencia maiúsculas).
#define WIFI_SSID  "SEU_WIFI"
#define WIFI_PASS  "SUA_SENHA"
// Redes extras (opcionais), por exemplo o roteador do celular para a apresentação:
// #define WIFI_SSID2 "OUTRA_REDE"
// #define WIFI_PASS2 "OUTRA_SENHA"
// #define WIFI_SSID3 "TERCEIRA_REDE"
// #define WIFI_PASS3 "TERCEIRA_SENHA"
#define MQTT_USER  ""      // vazio = anônimo
#define MQTT_PASS  ""
// A placa acha o servidor sozinha pelo aviso na rede (ver config.h, BEACON_PORT).
// Reserva, caso o aviso não chegue: IP do PC onde roda o broker (descubra com "ipconfig").
// #define MQTT_HOST  "192.168.0.10"
