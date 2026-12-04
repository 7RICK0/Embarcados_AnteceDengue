# Arquitetura (Atual, 03/12)

Diagramas em Mermaid (o GitHub desenha direto; para editar, basta mudar o texto). Tudo aqui reflete o código do branch `main`: `esp32-esp8266/src/main.cpp`, `applications/backend/main.py` e `applications/frontend/`.

## 1. Visão geral

```mermaid
flowchart LR
  S["DHT11 e potenciômetro"] --> F["ESP32 DevKit<br/>firmware FreeRTOS<br/>calcula o risco"]
  F --> L["Semáforo (3 LEDs)<br/>e tela LCD"]
  F == "MQTT por IPv6<br/>(IPv4 se faltar IPv6)" ==> B[("Broker Mosquitto<br/>:1883 no notebook")]
  B == "MQTT por IPv6 (::1)" ==> API["Servidor FastAPI :8000<br/>+ SQLite antecedengue.db"]
  API == "WebSocket e HTTP" ==> D["Painel no navegador"]
  API -- "HTTPS, só com risco alto" --> N["ntfy.sh e Telegram<br/>aviso no celular"]
```

Para achar o broker sem IP fixo, o servidor anuncia o endereço do broker a cada 2 segundos por UDP (porta 47474) na rede local; a placa escuta esse aviso ao ligar (seção 2).

A estação funciona sozinha: lê os sensores, calcula o risco e acende o semáforo mesmo sem Wi-Fi. O MQTT e o painel são camadas por cima.

## 2. Mensagens MQTT

Raiz dos tópicos: `antecedengue/v1/<estação>/` (detalhes de cada campo em [PROTOCOLO_MQTT.md](PROTOCOLO_MQTT.md)).

```mermaid
sequenceDiagram
  participant E as ESP32
  participant B as Broker
  participant S as Servidor
  participant D as Painel

  S-->>E: beacon UDP "antecedengue-broker 1883 <IPv6>"
  E->>B: conecta (testamento: status = "offline")
  E->>B: status = "online" (retido)
  E->>B: assina cmd
  loop a cada intervalo (padrão 10 s)
    E->>B: telemetry (JSON: T, UR, chuva, alerta, net, uptime)
    B->>S: telemetry
    S->>S: grava no SQLite, calcula alerta
    S->>D: WebSocket (leitura nova)
  end
  D->>S: POST /api/cmd/rec01 (ex.: intervalo, limiar, ligar/desligar)
  S->>B: cmd
  B->>E: cmd
  E->>B: ack (valores aplicados + limites de temperatura)
  B->>S: ack
  S->>D: WebSocket (ack)
  Note over E,B: se a placa cair, o broker publica status = "offline"
```

## 3. Tarefas do firmware (FreeRTOS)

```mermaid
flowchart TB
  ISR["Interrupção do pluviômetro<br/>(envs com botão/báscula;<br/>no DevKit a chuva vem do potenciômetro)"] -- "semáforo contador semRain" --> R[rain<br/>prioridade 3<br/>conta as básculas]
  R -- "contador rainTips" --> SEN
  SEN[sensor<br/>prioridade 2<br/>lê DHT e chuva a cada intervalo] -- "fila qReadings (30 leituras)" --> M[mqtt<br/>prioridade 2<br/>Wi-Fi, broker, envio e comandos]
  SEN -- "última leitura e risco" --> CFG[(estado compartilhado<br/>protegido por cfgMutex)]
  M -- "comandos recebidos" --> CFG
  CFG --> A[act<br/>prioridade 1<br/>semáforo e LED de link]
  CFG --> LCD[lcd<br/>prioridade 1<br/>tela 16x2]
  WDT[Watchdog] -. "reinicia a placa se<br/>sensor, mqtt ou act travar" .- SEN
```

- A fila guarda até 30 leituras (cerca de 5 min) quando o broker está fora; ao reconectar, a placa envia o que ficou guardado.
- O estado "ligado/desligado" fica salvo na memória da placa (NVS) e volta igual depois de reiniciar.
- Depois de 3 falhas seguidas com o broker, a placa tenta a próxima rede Wi-Fi da lista.

## 4. Banco de dados (SQLite)

```mermaid
erDiagram
  telemetry {
    int id PK
    text station_id
    int ts "hora da leitura (placa)"
    int recv_ts "hora de chegada (servidor)"
    real temperature_c
    real relative_humidity
    real rainfall_mm
    real battery_voltage
    real latitude
    real longitude
    int alert "1 se chuva ou calor passou do limite"
    text sensors "estado das peças"
    int fault
    int uptime_s
    text net "IPv4 ou IPv6"
  }
  events {
    int id PK
    int ts
    text station_id
    text kind "status, ack, cmd, alert, sensor_ok, sensor_erro, bad_payload"
    text detail
  }
```

`recv_ts - ts` é o atraso da mensagem mostrado no painel; saltos no `uptime_s` indicam leituras perdidas. Os dados ficam no arquivo `applications/backend/antecedengue.db` e continuam lá quando o servidor é reiniciado.
