# Ligações

## Atual: ESP32 DevKit na protoboard (env `devkit` / `devkit_ipv6`)

Esquema: [`circuito-devkit.svg`](circuito-devkit.svg) (editável) e [`circuito-devkit.png`](circuito-devkit.png).
Pinos definidos em `esp32-esp8266/platformio.ini` (env `devkit`) e `esp32-esp8266/include/config.h`.

![Circuito real](circuito-devkit.png)

| Função | GPIO | Ligação |
|---|---|---|
| 3,3 V para sensor e potenciômetro | 27 | GPIO27 fica em nível alto e alimenta o trilho + (a placa é larga e o pino 3V3 fica sem furinho livre na protoboard) |
| Temperatura e umidade | 32 | DHT11: dados no GPIO32, VCC no trilho + (GPIO27), GND no GND (sensor solto de 4 pernas: resistor de 10 kΩ entre dados e +) |
| Chuva simulada (pluviômetro) | 34 | potenciômetro: pontas no trilho + (GPIO27) e GND, pino do meio no GPIO34 (0 a 20 mm por leitura) |
| Semáforo vermelho | 33 | LED vermelho comum + resistor R em série, perna curta no GND |
| Semáforo amarelo | 25 | LED amarelo comum + resistor R em série, perna curta no GND |
| Semáforo verde | 26 | LED verde comum + resistor R em série, perna curta no GND |

Valor do resistor R dos LEDs: **não registrado** (conferir as cores do resistor na protoboard e anotar aqui). O firmware usa a corrente máxima dos pinos (`GPIO_DRIVE_CAP_3`); mesmo assim os LEDs ainda estão com pouco brilho (ver `docs/TESTES.md`).
| Tela LCD 16x2 (módulo I2C, 0x27) | 13 (SDA), 14 (SCL) | VCC no VIN/5V, GND no GND |
| LED link MQTT | 2 | LED azul da placa (sem fio) |

Semáforo e tela: verde = risco baixo; amarelo = atenção (choveu no intervalo ou ≥ 32 °C); vermelho = risco alto (chuva ≥ limiar ou ≥ 35 °C). A tela mostra temperatura, umidade, chuva do intervalo, nível de risco, `*` quando o MQTT está conectado e `6` quando a conexão é por IPv6.

Sinais de defeito: **amarelo piscando devagar** = sensor sem resposta (3 leituras seguidas falharam ou a tarefa do sensor travou; a tela mostra `FALHA: SENSOR`). **Amarelo piscando rápido 6 vezes ao ligar** = a placa reiniciou sozinha por travamento (watchdog), erro ou queda de energia. **LED azul da placa piscando** = sem conexão MQTT; aceso fixo = conectado.

Não ligar nada nos pinos RX0, TX0, D0, D12 e D15, nem nos pinos CMD/CLK/SD0–SD3 (placas de 38 pinos): são da gravação e da memória flash. Com fio neles a placa não liga (`invalid header`) nem aceita gravação.

Regras: entradas analógicas só em ADC1 (GPIO32–39) por causa do Wi-Fi; pinos de boot (0, 2, 4, 5, 12, 15) pedem cuidado.

## Simulação no Wokwi (env `wokwi`, ainda usada para testes sem a placa)

Arquivo usado pelo simulador: `esp32-esp8266/diagram.json` (com `wokwi.toml`).

| Função | GPIO | Wokwi |
|---|---|---|
| LED alerta | 4 | LED vermelho + resistor |
| LED link MQTT | 18 | LED azul + resistor |
| Pluviômetro / botão | 27 | botão → GND (pull-up interno) |
| Temp/UR | 32 | DHT22 |

---

## Histórico

### Substituída: placa RoboCore Wisdom (plano do Check Point, 17/11)
**O que mudou:** a estação passou a usar o ESP32 DevKit do grupo na protoboard (env `devkit`, criado em 13/11; montagem com DHT11, LCD e semáforo em 29/11). **Por quê:** o material da Wisdom não cita sensor de temperatura/umidade e os pinos vermelho/verde do LED RGB da placa não estavam documentados. Os envs `wisdom` e `wisdom_pot` foram removidos do firmware em 03/12 (continuam no branch `entrega-1-checkpoint`).

Fonte dos pinos da Wisdom: material da disciplina "ESP32 Prototipagem" (slide 8, "E na RoboCore Wisdom?").

| Função | GPIO | Observação |
|---|---|---|
| LED da barra | 4 | usado como LED de alerta |
| Canal azul do LED RGB | 18 | usado como LED de link MQTT |
| Botão da placa | 27 | simula a báscula da chuva (INPUT_PULLUP, FALLING) |
| Potenciômetro deslizante | 39 (VN) | reserva: pode simular temperatura/umidade |
| Luminosidade | I2C (APDS-9960) | não é LDR; pinos I2C não listados no material |
| Sensor de som | 36 | não ligar outro sinal nesse pino |

Semáforo proposto na época: LED RGB do kit na protoboard, R = GPIO25, G = GPIO26, B = GPIO33. Na montagem atual os mesmos pinos foram mantidos, mas com o vermelho no GPIO33 e o amarelo no GPIO25 (tabela acima).

### Substituída: semáforo com LED RGB no DevKit (29/11)
**O que mudou:** em 03/12 o LED RGB foi trocado por 3 LEDs comuns (verde, amarelo, vermelho), nos mesmos pinos. **Por quê:** o tipo de LED do kit não estava confirmado e o LED transparente de 2 pernas testado parecia trocar de cor sozinho, o que não serve para semáforo (registro em `docs/TESTES.md`). Ligação antiga, guardada como registro:

| Função | GPIO | Ligação (29/11) |
|---|---|---|
| Semáforo verde | 26 | LED RGB (cátodo comum → GND): só a perna G, resistor 47 Ω |
| Semáforo amarelo | 25 | LED RGB: pernas R (100 Ω) e G (47 Ω) juntas no mesmo pino |
| Semáforo vermelho | 33 | LED RGB: só a perna R, resistor 100 Ω |

### Substituída: circuito do Wokwi como circuito principal (03/11)
**O que mudou:** o circuito simulado deixou de ser o circuito de referência do projeto em 03/12, quando o esquema real (`circuito-devkit.svg`) foi desenhado. **Por quê:** o circuito real usa DHT11, potenciômetro, semáforo e LCD, que não existem na simulação. Cópia guardada em [`historico/wokwi-diagram.json`](historico/wokwi-diagram.json) e imagem em [`historico/wokwi-circuito.png`](historico/wokwi-circuito.png).
