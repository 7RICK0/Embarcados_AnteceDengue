# Testes e validação

Última atualização: 03/12/2026. Só está marcado como validado o que foi **executado de verdade**. Evidências em `docs/evidencias/`.

## Validado
- [x] **Firmware compila** nos ambientes `wokwi` e `devkit`, verificado a cada push pelo GitHub Actions (o `devkit_ipv6` compila localmente), com `espressif32@7.0.1` fixado no `platformio.ini`. A 8.0.0 (out/2026) quebrou o build no CI, por isso a versão fixa.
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
- [ ] Troca automática de rede Wi-Fi com a placa real (a lógica existe: após 3 falhas com o broker a placa tenta a próxima rede do `secrets.h`). Falta testar com o roteador do celular em 2,4 GHz.
- [ ] **Versão final da montagem**: passar a protoboard para uma caixa de papelão já montada e soldar os fios, para a apresentação na Tech Design.
- [ ] Sensor DHT22 real (o kit do grupo não tem; a montagem usa DHT11).
- [ ] Alerta por e-mail com envio real (só testado com envio simulado). O Telegram foi validado em 03/12 (ver abaixo).
- [ ] Alertas do Telegram no grupo da equipe (hoje vão para o chat privado de um integrante; o bot ainda não está no grupo).
- [ ] Env `devkit_ipv6` no CI (compila localmente; o CI compila `wokwi` e `devkit`). Os ambientes da placa Wisdom (`wisdom`, `wisdom_pot`) foram removidos em 03/12 e ficam no branch `entrega-1-checkpoint`..
- [x] ~~Mosquitto real~~: validado em 03/12 (ver abaixo).
- [x] **Montagem na protoboard do DevKit** (DHT11, potenciômetro, semáforo e tela LCD; ver `schematics/LIGACOES.md`). Validado em 03/12, ver abaixo.
- [x] **Placa física na rede**: Wi-Fi e MQTT com o broker local (IPv4). Validado em 03/12.
- [x] **MQTT da placa em IPv6** (env `devkit_ipv6`, arduino-esp32 3.1.3). Validado em 03/12, ver abaixo.
- [x] ~~Semáforo RGB da placa Wisdom~~ (substituído: o semáforo atual são 3 LEDs comuns no DevKit, acendendo pelo nível de risco).

## Problemas abertos na montagem (29/11, placa nova ESP32 DevKit V1 USB-C)
Teste de bancada em passos (programa separado, fora do repo). Resultado:
- [x] Placa nova grava e roda (o problema antigo era a placa e o cabo só de carga).
- [x] Tela LCD encontrada no I2C (0x27) e escrevendo.
- [x] ~~DHT11 não responde~~ (resolvido: lê temperatura e umidade). Registro do problema: Diagnóstico no pino de dados (GPIO32): a linha fica em nível alto (resistor de 10 kΩ ok), mas o sensor não responde ao pedido de leitura (0 transições em 6 ms; o normal são ~80). Suspeitas: perna mal encaixada, sensor de costas, fio do − ou ponte entre trilhos solta, ou sensor com defeito.
- [x] ~~Potenciômetro com valor pulando sozinho~~ (resolvido na montagem). Registro do problema: (0 ↔ 20 mm sem mexer): pino GPIO34 "solto" (fio fora da perna do meio ou mau contato). O firmware agora marca `pluviometro: instavel`.
- [x] LEDs do semáforo trocados por LEDs comuns (verde, amarelo, vermelho) e acendendo pelo nível de risco. Ainda com pouco brilho.

**O sistema não depende do hardware estar 100%:** a placa envia a leitura mesmo com peça em erro, e o dashboard mostra qual peça falhou (ver `PROTOCOLO_MQTT.md`, "Estado das peças").

## Validado em 29/11 (sem a placa, com o simulador)
- [x] Firmware com estado das peças compila nos 4 ambientes (`wokwi`, `wisdom`, `wisdom_pot`, `devkit`).
- [x] Backend: 17 testes passando (inclui erro de sensor, eventos só na mudança, banco antigo ganhando as colunas novas e avisos por Telegram/e-mail só na mudança de estado, com envio simulado).
- [x] Ponta a ponta local (broker `amqtt` + backend + `simulate_station.py --falha dht11`):
  - dashboard mostra "Sensor DHT11: erro: não encontrado", temperatura/umidade "erro" e semáforo em amarelo piscando;
  - com o sensor "consertado", tudo volta a "funcionando" e aparece o evento `sensor_ok`;
  - com a estação desligada, aparece "Estação sem enviar dados há X s" e o status `offline`.

## Validado em 03/12 (placa real ESP32 DevKit)
- [x] Ponta a ponta com a placa: DHT11 + potenciômetro → Wi-Fi → MQTT (broker `amqtt` no notebook) → backend → dashboard, leitura a cada 10 s.
- [x] Placa acha o notebook sozinha na rede (aviso UDP na porta 47474), sem gravar o IP no firmware.
- [x] Botão "Ativar/Desativar estação" no dashboard → `cmd` → `ack` da placa; tela LCD mostra o estado.
- [x] **IPv6 no notebook**: broker escutando em `0.0.0.0:1883` e `[::]:1883`; backend conectado ao broker por `::1` (`/api/health` → `"ip":"IPv6"`); dashboard atendendo em IPv4 e IPv6 na porta 8000 (`http://[::1]:8000`).
- [x] **Placa em IPv6 de ponta a ponta** (env `devkit_ipv6`): a placa recebe o IPv6 do notebook no aviso UDP e conecta no broker pelo endereço local `fe80::`. Log da placa: `[mqtt] tentando IPv6 fe80::1f28:… (zona 2)` → `[mqtt] conectado por IPv6`. No Windows (`netstat`): conexão `[fe80::1f28…%3]:1883 ↔ [fe80::c2cd:d6ff:fed0:96e4%3]` ESTABLISHED. Telemetria com `"net":"IPv6"` e selo do dashboard "IPv6". Evidência: `dashboard-placa-ipv6.png`.
- [x] Volta automática para IPv4: sem a "zona" do endereço local, a conexão IPv6 falhou ("Host is unreachable") e a placa seguiu em IPv4 sem parar de enviar.
- [x] A rede de casa só tem IPv6 local (link-local, sem IPv6 global), por isso a placa usa `fe80::`. Numa rede com IPv6 global, o aviso manda o endereço global primeiro.
- [x] Histórico guardado no SQLite: ao reabrir o dashboard, os últimos 30 dias voltam (leituras de mais de 2 h atrás vêm resumidas); períodos de placa desligada aparecem como buraco no gráfico, não como zero.
- [x] Atraso placa → servidor (média das últimas 30 leituras): ≈ 1,2 s em IPv4 e ≈ 1,3 s em IPv6. Leituras perdidas: 0 de 180 (IPv4) e 0 de 71 (IPv6), sem reinícios do servidor durante a contagem.
- Observação: a versão mais nova da plataforma pioarduino (61.4.0, "stable") falhou ao instalar dependências no Windows e quebrou o ambiente Python do PlatformIO (reparado). Por isso o `devkit_ipv6` fixa a 53.03.13.
- [x] Exportação CSV (`/api/export.csv?station=rec01`) abre no Excel.
- [x] **Mosquitto 2.1.4 oficial** no notebook (`applications/mosquitto/mosquitto-pc.conf`): escutando em `0.0.0.0:1883` e `[::]:1883`; a placa conectou por IPv6 link-local e o servidor por `::1`, com o painel mostrando "IPv6". O `iniciar.bat` usa o Mosquitto quando está instalado e o `amqtt` quando não está.
- [x] **Aviso pelo ntfy**: com `NTFY_TOPIC` no `.env`, o botão "Mandar aviso de teste" do painel entregou a mensagem no tópico do ntfy (conferido pela API do ntfy.sh). Os testes automáticos não enviam mensagens reais. Falta conferir no app do celular de cada integrante.
- [x] **Estado "ativo" guardado na placa (NVS)**: depois de "Reiniciar placa" pelo painel, a placa voltou ativa sozinha, sem novo comando.
- [x] Limites de temperatura (32 °C atenção / 35 °C alto) vêm da placa no `ack` e o painel e o servidor usam os mesmos valores.
- [x] Backend: 25 testes passando.
- [x] **Aviso pelo Telegram (envio real)**: com `TELEGRAM_TOKEN` e `TELEGRAM_CHAT_ID` no `.env`, o servidor mostrou os canais `ntfy, telegram`. O botão de teste do painel entregou a mensagem no Telegram, e um alerta real da placa (rec01, chuva de 20,0 mm com limite de 10 mm) chegou sozinho às 21:55. Evidência: `telegram-alerta.png`.
- [x] **Semáforo e tela nos três níveis**: verde/BAIXO (0,0 mm), amarelo/ATENÇÃO (6,4 e 7,9 mm) e vermelho/ALTO (20,0 mm), girando o potenciômetro. Evidências: `fotos/semaforo-sequencia.jpg` e `fotos/lcd-*.jpg`.

## Medições para o relatório
| Métrica | Como medir |
|---|---|
| Latência ponta a ponta | `timestamp` do ESP32 vs `recv_ts` do backend (NTP; não usar o Wokwi). O dashboard mostra em "Atraso da mensagem" e o CSV traz `latencia_s` por leitura |
| Perda de mensagens | contagem esperada (tempo/intervalo) vs recebida em 48–72 h. O dashboard mostra a última hora em "Leituras perdidas" (pelo `uptime_s` da placa) |
| Precisão T/UR | comparar com termômetro de referência / INMET |
| Pluviômetro | despejar volume conhecido, calcular `MM_PER_TIP` |
| Disponibilidade | % de tempo `online` (tabela `events`) |
| IPv4 × IPv6 | repetir latência e perda nas duas pilhas; registrar o `ip` de `/api/health` |
