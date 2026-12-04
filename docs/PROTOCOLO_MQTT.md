# Protocolo MQTT (v1)

Prefixo: `antecedengue/v1/{station_id}/`

| Tópico | Sentido | QoS | Retain | Payload |
|---|---|---|---|---|
| `telemetry` | ESP32 → broker | 0 no firmware (limitação PubSubClient); backend assina em 1 | não | JSON abaixo |
| `status` | ESP32 → broker | 1 (LWT) | **sim** | `online` / `offline` |
| `cmd` | dashboard → ESP32 | 1 | não | `{"led":bool,"interval_s":2..3600,"rain_alert_mm":>=0,"restart":true,"ativo":bool}` (campos opcionais) |
| `ack` | ESP32 → broker | 0 | não | config efetiva após aplicar `cmd`: `{"interval_s":10,"rain_alert_mm":10,"led":false,"ativo":true,"temp_atencao_c":32,"temp_alerta_c":35}` |

Os limites de temperatura do semáforo ficam só no firmware (`config.h`); o servidor e o painel aprendem os valores pelo `ack`.

## Telemetria
```json
{"station_id":"rec01","timestamp":1760000000,"latitude":-8.0476,"longitude":-34.877,
 "temperature_c":28.5,"relative_humidity":70.2,"rainfall_mm":0.4,"battery_voltage":null}
```
`rainfall_mm` = chuva acumulada **desde a leitura anterior** (basculadas × `MM_PER_TIP`). `timestamp` = epoch UTC via NTP (0 se ainda sem NTP).

### Estado das peças (desde 29/11)
A placa envia a leitura **mesmo quando um sensor falha**, para o dashboard mostrar o erro em vez de simplesmente parar de receber dados:
```json
{"temperature_c":null,"relative_humidity":null,"rainfall_mm":3.1,
 "sensors":{"dht11":"erro","pluviometro":"ok","lcd":"ok"},"fault":true,"uptime_s":42}
```
| Campo | Significado |
|---|---|
| `sensors.{peça}` | `ok`, `erro` (não respondeu), `instavel` (leitura pulando: mau contato) ou `ausente` (não encontrada no boot) |
| `fault` | placa em modo falha (sensor sem resposta 3 leituras seguidas): semáforo com amarelo piscando |
| `uptime_s` | segundos desde que a placa ligou (mostra se ela reiniciou) |
| `net` | versão de IP da conexão da placa com o broker: `"IPv4"` ou `"IPv6"` |

Com o sensor de T/UR em erro, `temperature_c` e `relative_humidity` vão `null`. O backend registra um evento `sensor_erro` / `sensor_ok` só quando o estado de uma peça **muda**. Campos opcionais: firmware antigo e simulador sem `--falha` continuam aceitos.

### Ativar / desativar a estação (desde 03/12)
A placa guarda o estado ativado/desativado na memória interna (NVS) e volta assim depois de reiniciar ou ficar sem energia. Na primeira vez, sem nada guardado, o env `devkit` liga **desativado** (`LIGA_ATIVA=0`): continua conectada para ouvir comandos, mas não mede nem envia leitura, a tela mostra "desativado" e o semáforo fica apagado. O botão "Ativar estação" do dashboard manda `{"ativo":true}`; a tela mostra "ativado" por 2 s e volta para os valores. O `ack` traz `"ativo":bool`. Os outros envs ligam ativos.

### Descoberta do broker na rede local
O backend (quando o broker roda no mesmo PC) avisa a cada 2 s, por UDP broadcast na porta 47474, a mensagem `antecedengue-broker 1883 fe80::…,2804::…` (porta e, se houver, os IPv6 do PC naquela placa de rede). A placa ouve por até 3 s antes de conectar; com o firmware `devkit_ipv6` tenta primeiro os IPv6 da mensagem e, se nenhum responder, usa o IPv4 de quem mandou; sem aviso, usa o `MQTT_HOST` do `secrets.h`. Assim o mesmo firmware funciona no Wi-Fi de casa e no roteador do celular. A placa tenta as redes `WIFI_SSID`, `WIFI_SSID2` e `WIFI_SSID3` em sequência. Desligar o aviso: `BEACON=0`.

## Robustez
- LWT `offline` retido: o dashboard detecta queda sem polling.
- Reconexão Wi-Fi/MQTT com backoff exponencial (1 s → 15 s); fila FreeRTOS de 30 leituras como buffer offline; watchdog de 30 s.
- Para QoS1 real na publicação, trocar PubSubClient por AsyncMqttClient/esp-mqtt (ver riscos).

## Segurança (entrega)
`allow_anonymous false`, `password_file`, `acl_file` (estação só escreve em `.../{id}/#` e lê `.../{id}/cmd`). Credenciais em `secrets.h` (gitignored).

## IPv6 (obrigatório)
O edital cobra IPv6 em "Funcionamento" e dá bônus pela infraestrutura. O projeto trata como obrigatório:
- **Broker:** no notebook, o `iniciar.bat` sobe o Mosquitto 2.1.4 com `applications/mosquitto/mosquitto-pc.conf` (listeners `0.0.0.0:1883` e `[::]:1883`; validado em 03/12). Sem Mosquitto instalado, usa o `amqtt` com `amqtt.yaml` (mesmos dois listeners). Em Docker: `docker-compose.ipv6.yml` (não testado). O serviço do Windows que o instalador do Mosquitto cria deve ficar parado: ele escuta só em `127.0.0.1`/`::1` e ocupa a porta 1883.
- **Backend:** `MQTT_HOST` aceita IPv6 literal (`::1`, usado pelo `iniciar.bat`); `python main.py` serve a API em IPv4 e IPv6 na mesma porta (no Windows, `uvicorn --host ::` só atende IPv6). `GET /api/health` devolve `"ip": "IPv6"|"IPv4"` e o dashboard mostra o badge.
- **Firmware (placa real):** no env `devkit` (arduino-esp32 2.x) a placa ganha IPv6, mas o cliente de rede só conecta em IPv4. O env `devkit_ipv6` (arduino-esp32 3.x, plataforma pioarduino) conecta no broker pelo IPv6 que vem no aviso UDP, com volta automática para IPv4. Detalhes antigos: `USE_IPV6` chama `WiFi.enableIPv6()` antes do `WiFi.begin` e imprime o endereço link-local. `MQTT_HOST` recebe o IPv6 do broker. **A validar na Wisdom:** depende da versão do arduino-esp32 e do PubSubClient conectarem a um endereço IPv6; se não conectar, documentar a tentativa e o motivo no relatório (e testar a pilha IPv6 com o simulador e o backend).
- **Rede:** o Wi-Fi/hotspot precisa distribuir IPv6; sem IPv6 global, usar endereços ULA/link-local numa rede local do grupo.
- **Medição:** repetir latência e perda de mensagens em IPv4 e IPv6 (ver `docs/TESTES.md`).
