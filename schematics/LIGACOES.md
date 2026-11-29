# Ligações

Fonte dos pinos da Wisdom: material da disciplina "ESP32 Prototipagem" (slide 8, "E na RoboCore Wisdom?").

## Wisdom: confirmado no material
| Função | GPIO | Observação |
|---|---|---|
| LED da barra | 4 | usado como LED de alerta |
| Canal azul do LED RGB | 18 | usado como LED de link MQTT |
| Botão da placa | 27 | simula a báscula da chuva (INPUT_PULLUP, FALLING) |
| Potenciômetro deslizante | 39 (VN) | reserva: pode simular temperatura/umidade |
| Luminosidade | I2C (APDS-9960) | não é LDR; pinos I2C não listados no material |
| Sensor de som | 36 | **não ligar outro sinal nesse pino** |

## Ainda sem confirmação (ver "Driver BlackBoard Wisdom")
- Pinos **vermelho e verde** do LED RGB da placa (só o azul, GPIO18, está no material).
- Sensor de **temperatura e umidade** da placa: o material não cita nenhum. Se não existir, usar sensor do Laboratório Garagem (DHT22/DHT11 ou LM35) em pino ADC1/livre, ou o potenciômetro (GPIO39) como simulação.
- Pinos I2C do APDS-9960 e do possível sensor de T/UR (padrão da ESP32: SDA 21, SCL 22).

## Semáforo (proposta até confirmar o RGB da placa)
LED RGB do kit na protoboard, um resistor por canal: R = GPIO25, G = GPIO26, B = GPIO33 (pinos "seguros" do material). O amarelo vem de vermelho + verde. Se a cor ficar ruim, usar os 3 LEDs separados (vermelho, amarelo, verde) nos mesmos pinos.

## Wokwi
| Função | GPIO | Wokwi |
|---|---|---|
| LED alerta | 4 | LED vermelho + resistor |
| LED link MQTT | 18 | LED azul + resistor |
| Pluviômetro / botão | 27 | botão → GND (pull-up interno) |
| Temp/UR | 32 | DHT22 |

## ESP32 DevKit (placa do grupo, env `devkit`)
| Função | GPIO | Ligação |
|---|---|---|
| 3,3 V para sensor e potenciômetro | 27 | GPIO27 fica em nível alto e alimenta o trilho + (a placa é larga e o pino 3V3 fica sem furinho livre na protoboard) |
| Temperatura e umidade | 32 | DHT11: dados no GPIO32, VCC no trilho + (GPIO27), GND no GND (sensor solto de 4 pernas: resistor de 10 kΩ entre dados e +) |
| Chuva simulada (pluviômetro) | 34 | potenciômetro: pontas no trilho + (GPIO27) e GND, pino do meio no GPIO34 (0 a 20 mm por leitura) |
| Semáforo verde | 26 | LED RGB (cátodo comum → GND): só a perna G, resistor 47 Ω |
| Semáforo amarelo | 25 | LED RGB: pernas R (100 Ω) e G (47 Ω) juntas no mesmo pino (vermelho + verde = amarelo) |
| Semáforo vermelho | 33 | LED RGB: só a perna R, resistor 100 Ω |
| Tela LCD 16x2 (módulo I2C) | 13 (SDA), 14 (SCL) | VCC no VIN/5V, GND no GND |
| LED link MQTT | 2 | LED azul da placa (sem fio) |

Semáforo e tela: verde = risco baixo; amarelo = atenção (choveu no intervalo ou ≥ 32 °C); vermelho = alto (chuva ≥ limiar ou ≥ 35 °C). A tela mostra temperatura, umidade, chuva do intervalo, nível de risco e `*` quando o MQTT está conectado.

Sinais de defeito: **amarelo piscando devagar** = sensor sem resposta (3 leituras seguidas falharam ou a tarefa do sensor travou; a tela mostra `FALHA: SENSOR`). **Amarelo piscando rápido 6 vezes ao ligar** = a placa reiniciou sozinha por travamento (watchdog), erro ou queda de energia. **LED azul da placa piscando** = sem conexão MQTT; aceso fixo = conectado.

Não ligar nada nos pinos RX0, TX0, D0, D12 e D15, nem nos pinos CMD/CLK/SD0–SD3 (placas de 38 pinos): são da gravação e da memória flash. Com fio neles a placa não liga (`invalid header`) nem aceita gravação.

Regras: entradas analógicas só em ADC1 (GPIO32–39) por causa do Wi-Fi; pinos de boot (0, 2, 4, 5, 12, 15) pedem cuidado; HC-SR04 exige divisor 5 V→3,3 V no echo.
Arquivo do Wokwi: `esp32-esp8266/diagram.json` (cópia em `schematics/wokwi-diagram.json`; imagem do circuito em `schematics/wokwi-circuito.png`).
