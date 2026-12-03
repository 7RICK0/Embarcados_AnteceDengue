# AnteceDengue Station (G15)

[![CI](https://github.com/7RICK0/Embarcados_AnteceDengue/actions/workflows/ci.yml/badge.svg)](https://github.com/7RICK0/Embarcados_AnteceDengue/actions/workflows/ci.yml)

Estação meteorológica IoT (ESP32 + FreeRTOS + MQTT) que monitora temperatura, umidade e chuva para antecipar condições favoráveis ao *Aedes aegypti*. Projeto de **Sistemas Embarcados** – CESAR School.

```
ESP32 (sensores + atuadores) --MQTT--> Mosquitto --> Backend FastAPI (SQLite) --WebSocket/REST--> Dashboard
        ^                                                                                              |
        +------------------------------ MQTT cmd (LED, intervalo, limiar) <---------------------------+
```

## Integrantes
| Nome | GitHub | Papel |
|---|---|---|
| Artur Souto Maior Pifano Montalvão | [ArturSouto](https://github.com/ArturSouto) | Montagem física na protoboard e testes do circuito |
| Eduardo Roma | [Duduroma](https://github.com/Duduroma) | Relatório técnico (modelo CSBC) e esquemáticos |
| Erick Acioli Belo (representante) | [7RICK0](https://github.com/7RICK0) | Coordenação e repositório; firmware (FreeRTOS e MQTT), back-end, dashboard, integração, IPv6 e CI |
| Lui Manso | [Luivazmanso7](https://github.com/luivazmanso7) | Testes e medições (latência e perda em IPv4/IPv6) e calibração do pluviômetro |
| Rodrigo Lucena | | Semáforo de risco (LED RGB) e apresentação na Mostra |

## Estrutura
| Pasta | Conteúdo |
|---|---|
| `esp32-esp8266/` | Firmware PlatformIO (FreeRTOS), `diagram.json` + `wokwi.toml` |
| `applications/backend/` | API FastAPI + ponte MQTT + SQLite + testes |
| `applications/frontend/` | Dashboard (HTML/JS, tempo real via WebSocket) |
| `applications/tools/` | `simulate_station.py` – estação virtual p/ desenvolver sem hardware; `iniciar.bat` / `parar.bat` |
| `applications/mosquitto/` | Config do broker |
| `schematics/` | Tabela de ligações (Wokwi e ESP32 DevKit), diagrama do Wokwi e imagem do circuito |
| `docs/` | Protocolo MQTT, plano de testes, evidências (`docs/evidencias/`) e relatório do Check Point |

## Rodando no Windows (atalho)
`applications/tools/iniciar.bat` liga o broker (amqtt, instalado sozinho na primeira vez em `applications/.broker-venv`), o servidor e abre o dashboard em http://127.0.0.1:8000. `parar.bat` desliga tudo. A placa acha o PC sozinha na rede (ver `docs/PROTOCOLO_MQTT.md`).

O atalho já liga o **IPv6**: o broker escuta em IPv4 e IPv6, o servidor fala com o broker por `::1` e o painel abre também em `http://[::1]:8000`. O selo no topo do painel mostra a versão de IP do servidor e da placa.

As leituras ficam guardadas em `applications/backend/antecedengue.db` (fora do git). Ao reabrir, o painel mostra os últimos 30 dias, e o link "Baixar dados (CSV)" gera a planilha com tudo, incluindo o atraso de cada leitura.

## Rede na apresentação (Wi-Fi)
- **O notebook precisa estar ligado** com o `iniciar.bat` aberto: a placa só mede e envia; quem guarda os dados e mostra o dashboard é o servidor no notebook.
- **Placa, notebook e celular precisam estar na mesma rede Wi-Fi.** No celular, o dashboard abre em `http://IP-do-notebook:8000` (o IP aparece com `ipconfig`).
- **Evitar o Wi-Fi da faculdade:** redes com página de login não funcionam no ESP32, e redes que isolam os aparelhos impedem a placa de achar o notebook.
- **Usar o roteador do celular:** ligar o roteador, conectar o notebook nele e deixar o nome e a senha como segunda rede no `secrets.h` (`WIFI_SSID2` / `WIFI_PASS2`). A placa tenta as redes em sequência e acha o notebook sozinha, sem regravar o IP.
- O nome da rede diferencia maiúsculas e minúsculas: copiar exatamente como aparece no celular.

## Rodando (sem hardware)
Caminho validado (sem Docker): instale o Mosquitto e rode o backend.
```bash
cd applications/backend && pip install -r requirements.txt && uvicorn main:app   # dashboard em http://localhost:8000
pip install paho-mqtt
python applications/tools/simulate_station.py --station rec02 --interval 3
```
Com Docker (ainda não validado, ver `docs/TESTES.md`): `docker compose up --build` sobe o broker na porta 1883 e o dashboard em http://localhost:8000.

## IPv6 
```bash
docker compose -f docker-compose.yml -f docker-compose.ipv6.yml up --build   # Docker com IPv6 ligado
python applications/tools/simulate_station.py --host ::1 --station rec02      # simulador por IPv6
```
O dashboard mostra o badge **IPv6/IPv4** (versão de IP da conexão backend↔broker). Detalhes e pontos a validar em `docs/PROTOCOLO_MQTT.md`.

## Testes
```bash
cd applications/backend && pip install pytest httpx && pytest -q
```
O GitHub Actions roda os testes do backend e compila todos os ambientes do firmware a cada push.

## Firmware
1. `cp esp32-esp8266/include/secrets.example.h esp32-esp8266/include/secrets.h` e preencha (**não commitar**).
2. Ajuste `MQTT_HOST` / `STATION_ID` em `include/config.h`.
3. Simulação: `pio run -e wokwi`, abra `esp32-esp8266/` no VS Code com a extensão **Wokwi Simulator** e clique em ▶ no `diagram.json` (o `wokwi.toml` carrega o firmware compilado pelo PlatformIO; o editor do site wokwi.com não serve para este projeto).
4. Para ver a simulação no dashboard: rode o backend com `MQTT_HOST=broker.hivemq.com` (o firmware do Wokwi publica nesse broker público como `rec01`).

| Ambiente | Placa | Gravar |
|---|---|---|
| `devkit` | ESP32 DevKit na protoboard (placa do grupo): DHT11 mede T/UR, potenciômetro simula o pluviômetro, semáforo de 3 LEDs e tela LCD. Ligação em `schematics/LIGACOES.md` | `pio run -e devkit -t upload` |
| `wisdom` | BlackBoard Wisdom com sensor HTU21D | `pio run -e wisdom -t upload` |
| `wisdom_pot` | BlackBoard Wisdom sem sensor (deslizante simula T/UR) | `pio run -e wisdom_pot -t upload` |
| `devkit_ipv6` | **Usar este na apresentação.** Mesma montagem do `devkit`, com arduino-esp32 3.1.3: a placa conecta no broker por IPv6 (volta para IPv4 sozinha se não der) | `pio run -e devkit_ipv6 -t upload` |
| `wokwi` | Simulação | `pio run -e wokwi` |

## Status
Ver `docs/TESTES.md` para o que foi validado e o que ainda falta testar na placa. Relatório do Check Point: `docs/Relatorio_CheckPoint_G15.pdf`.
