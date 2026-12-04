// copie para secrets.h (ignorado pelo git) e preencha.
#pragma once
// redes wi-fi: a placa tenta uma de cada vez ate conectar (o nome diferencia maiusculas).
#define WIFI_SSID  "SEU_WIFI"
#define WIFI_PASS  "SUA_SENHA"
// redes extras (opcionais), por exemplo o roteador do celular para a apresentacao:
// #define WIFI_SSID2 "OUTRA_REDE"
// #define WIFI_PASS2 "OUTRA_SENHA"
// #define WIFI_SSID3 "TERCEIRA_REDE"
// #define WIFI_PASS3 "TERCEIRA_SENHA"
#define MQTT_USER  ""      // vazio = anonimo
#define MQTT_PASS  ""
// a placa acha o servidor sozinha pelo aviso na rede (ver config.h, BEACON_PORT).
// reserva, caso o aviso nao chegue: ip do pc onde roda o broker (descubra com "ipconfig").
// #define MQTT_HOST  "192.168.0.10"
