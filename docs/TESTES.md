# Testes e validação

Última atualização: 13/11/2026. Só está marcado como validado o que foi **executado de verdade**. Evidências em `docs/evidencias/`.

## Validado
- [x] **Firmware compila** em todos os ambientes (`wokwi`, `wisdom`, `wisdom_pot` e `devkit`), verificado a cada push pelo GitHub Actions, com `espressif32@7.0.1` fixado no `platformio.ini`. A 8.0.0 (out/2026) quebrou o build no CI, por isso a versão fixa.
- [x] **Placa física (ESP32 DevKit)**: firmware gravado pela USB (CP210x), inicializa e roda as tarefas do FreeRTOS; LED azul da placa (GPIO2) funcionando como LED de link. Evidência: Figura 2 do relatório do Check Point (`docs/Relatorio_CheckPoint_G15.pdf`).
- [x] **Backend**: 10 testes unitários (`pytest`) passando, local e no CI (inclui a sincronização do limiar de chuva vindo do `ack`).
- [x] **Wokwi (VS Code)**: firmware sobe, conecta no Wi-Fi `Wokwi-GUEST` e no broker público `broker.hivemq.com` (`[mqtt] conectado`). Evidência: `wokwi-vscode-mqtt-conectado.png`.
- [x] **Ponta a ponta com o Wokwi**: estação `rec01` (Wokwi) → HiveMQ → backend → dashboard, com os valores do DHT22 simulado (24 °C / 40 %).
- [x] **Comando de descida no Wokwi**: botão "LED ligar" no dashboard → `cmd` → firmware respondeu `ack` `{"led":true}` em ~1 s. Evidência: `dashboard-wokwi-rec01-ack.jpg`.
- [x] **Dashboard no navegador**: cards, gráficos, lista de eventos, troca de estação, badge de IP e WebSocket "ao vivo"; sem erros no console. Alerta de chuva disparando com o simulador (`g15sim`).
- [x] **IPv6 em loopback**: broker escutando **só** em `[::1]:1884`; simulador e backend conectados por `::1`; API servida em `http://[::1]:8001`; `/api/health` → `"ip":"IPv6"`; `cmd` → `ack` por IPv6. Evidência: `dashboard-ipv6.jpg`.

## Observações dos testes
- O relógio do Wokwi fica ~600 s atrás do PC (`recv_ts - ts ≈ 600`). **Latência não pode ser medida no Wokwi**; só na placa real com NTP.
- O Wokwi não simula IPv6 (por isso `USE_IPV6` só liga fora do env `wokwi`, ver `config.h`).
- A rede usada no teste só tinha IPv6 link-local (sem IPv6 global), então não deu para testar IPv6 com broker na internet.
- Dashboard: corrigido XSS (nome de estação/eventos vindos do broker público eram inseridos como HTML).

## NÃO validado ainda
- [ ] Interação manual no Wokwi: apertar o botão de chuva (GPIO27) até passar do limiar e ver o LED vermelho; LED azul fixo com MQTT ok.
- [ ] `docker-compose.yml` e `docker-compose.ipv6.yml` (Docker Desktop não subiu na máquina de teste).
- [ ] Mosquitto real (o teste IPv6 usou o broker Python `amqtt` como substituto).
- [ ] **Montagem na protoboard do DevKit** (potenciômetro, botão, LED de alerta, semáforo e tela LCD; ver `schematics/LIGACOES.md`).
- [ ] Sensor DHT22 real (o kit do grupo ainda não tem; env `devkit_dht` pronto).
- [ ] **Placa física na rede**: Wi-Fi, MQTT com o broker local e IPv6 (`WiFi.enableIpV6()`).
- [ ] Semáforo RGB por nível de risco (pinos R/G da placa ainda sem confirmação).

## Problemas abertos na montagem (29/11, placa nova ESP32 DevKit V1 USB-C)
Teste de bancada em passos (programa separado, fora do repo). Resultado:
- [x] Placa nova grava e roda (o problema antigo era a placa e o cabo só de carga).
- [x] Tela LCD encontrada no I2C (0x27) e escrevendo.
- [ ] **DHT11 não responde.** Diagnóstico no pino de dados (GPIO32): a linha fica em nível alto (resistor de 10 kΩ ok), mas o sensor não responde ao pedido de leitura (0 transições em 6 ms; o normal são ~80). Suspeitas: perna mal encaixada, sensor de costas, fio do − ou ponte entre trilhos solta, ou sensor com defeito.
- [ ] **Potenciômetro com valor pulando sozinho** (0 ↔ 20 mm sem mexer): pino GPIO34 "solto" (fio fora da perna do meio ou mau contato). O firmware agora marca `pluviometro: instavel`.
- [ ] LEDs do semáforo: tipo de LED ainda não confirmado (o LED transparente de 2 pernas parece trocar de cor sozinho, o que não serve para semáforo).

**O sistema não depende do hardware estar 100%:** a placa envia a leitura mesmo com peça em erro, e o dashboard mostra qual peça falhou (ver `PROTOCOLO_MQTT.md`, "Estado das peças").

## Validado em 29/11 (sem a placa, com o simulador)
- [x] Firmware com estado das peças compila nos 4 ambientes (`wokwi`, `wisdom`, `wisdom_pot`, `devkit`).
- [x] Backend: 17 testes passando (inclui erro de sensor, eventos só na mudança, banco antigo ganhando as colunas novas e avisos por Telegram/e-mail só na mudança de estado, com envio simulado).
- [x] Ponta a ponta local (broker `amqtt` + backend + `simulate_station.py --falha dht11`):
  - dashboard mostra "Sensor DHT11: erro: não encontrado", temperatura/umidade "erro" e semáforo em amarelo piscando;
  - com o sensor "consertado", tudo volta a "funcionando" e aparece o evento `sensor_ok`;
  - com a estação desligada, aparece "Estação sem enviar dados há X s" e o status `offline`.

## Medições para o relatório
| Métrica | Como medir |
|---|---|
| Latência ponta a ponta | `timestamp` do ESP32 vs `recv_ts` do backend (NTP; não usar o Wokwi) |
| Perda de mensagens | contagem esperada (tempo/intervalo) vs recebida em 48–72 h |
| Precisão T/UR | comparar com termômetro de referência / INMET |
| Pluviômetro | despejar volume conhecido, calcular `MM_PER_TIP` |
| Disponibilidade | % de tempo `online` (tabela `events`) |
| IPv4 × IPv6 | repetir latência e perda nas duas pilhas; registrar o `ip` de `/api/health` |
