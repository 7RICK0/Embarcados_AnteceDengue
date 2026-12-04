# AnteceDengue Station (G15)

[![CI](https://github.com/7RICK0/Embarcados_AnteceDengue/actions/workflows/ci.yml/badge.svg)](https://github.com/7RICK0/Embarcados_AnteceDengue/actions/workflows/ci.yml)

Estação meteorológica IoT com ESP32 e FreeRTOS que mede temperatura, umidade e chuva, mostra o risco num semáforo de três LEDs e envia os dados por MQTT (sobre IPv6) para um servidor com painel em tempo real e alertas no celular. O objetivo é acompanhar quando o clima fica favorável ao *Aedes aegypti* em Recife.

<table align="center"><tr><td align="center">
<a href="docs/Projeto_Embarcados_Grupo15.pdf"><img src="docs/capa-relatorio.png" width="420" alt="Capa do relatório final"></a><br>
<a href="docs/Projeto_Embarcados_Grupo15.pdf"><b>Relatório final (PDF)</b></a>
</td></tr></table>

Projeto da disciplina **Sistemas Embarcados** (CESAR School), a partir do desafio "Limitações na Antecipação de Surtos de Dengue na Cidade do Recife", do Banco de Oportunidades da Prefeitura do Recife.

- **Arquitetura e diagramas:** [`docs/ARQUITETURA.md`](docs/ARQUITETURA.md)
- **Protocolo MQTT:** [`docs/PROTOCOLO_MQTT.md`](docs/PROTOCOLO_MQTT.md)
- **Testes e evidências:** [`docs/TESTES.md`](docs/TESTES.md) e [`docs/evidencias/`](docs/evidencias/)
- **Circuito:** [`schematics/circuito-devkit.png`](schematics/circuito-devkit.png) e [`schematics/LIGACOES.md`](schematics/LIGACOES.md)

![Semáforo nos três níveis de risco](docs/evidencias/fotos/semaforo-sequencia.jpg)

## Integrantes
| Nome | GitHub | Papel |
|---|---|---|
| Artur Souto Maior Pifano Montalvão | [ArturSouto](https://github.com/ArturSouto) | Montagem física na protoboard e testes do circuito |
| Eduardo Roma | [Duduroma](https://github.com/Duduroma) | Relatório técnico (modelo CSBC) e esquemáticos; ajustes no painel (HTML, CSS e JavaScript) |
| Erick Acioli Belo (representante) | [7RICK0](https://github.com/7RICK0) | **Coordenação geral** do projeto e do repositório; arquitetura do sistema; firmware em FreeRTOS (tarefas, fila, mutex, watchdog) e MQTT; comunicação em IPv6 de ponta a ponta (bônus); back-end (FastAPI e SQLite); dashboard em tempo real; alertas no Telegram e no ntfy (bônus); integração com a placa real, testes e CI |
| Lui Manso | [Luivazmanso7](https://github.com/luivazmanso7) | Testes e medições (latência e perda em IPv4/IPv6) e calibração do pluviômetro |

## Como funciona
```
DHT11 + potenciômetro -> ESP32 (FreeRTOS) -> semáforo de 3 LEDs e tela LCD   (funciona sem rede)
                            |
                            | MQTT por IPv6 (IPv4 se faltar IPv6)
                            v
                    Mosquitto (porta 1883) -> servidor FastAPI + SQLite -> painel no navegador
                                                        |
                                                        +-> alertas no ntfy e no Telegram
```
- A placa lê os sensores a cada 10 s e calcula o risco sozinha: **verde** (sem chuva e temperatura normal), **amarelo** (chovendo ou ≥ 32 °C) e **vermelho** (chuva acima do limite, 10 mm por padrão, ou ≥ 35 °C).
- **Amarelo piscando** = sensor com defeito. **Semáforo apagado** = estação desativada pelo painel.
- O painel mostra os valores, gráficos de até 30 dias, a saúde de cada peça, o atraso das mensagens e as leituras perdidas, e envia comandos para a placa (ativar/desativar, intervalo, limite de chuva, reiniciar).
- Quando o risco fica alto, a estação cai ou um sensor falha, o servidor avisa pelo **ntfy** e pelo **Telegram** (só na mudança de estado, sem repetir).

## Estrutura
```
├── README.md          # Descrição do projeto, requisitos, instruções.
├── /docs              # Relatório em PDF (CSBC - ABNT2), arquitetura, protocolo MQTT, testes e evidências.
├── /applications      # Códigos Backend (FastAPI + SQLite) + Frontend (painel) + Outros (Mosquitto, scripts, simulador).
│   ├── /backend       # Servidor FastAPI: ponte MQTT, SQLite, REST, WebSocket, alertas e testes.
│   ├── /frontend      # Painel (HTML, CSS e JavaScript, tempo real por WebSocket).
│   ├── /mosquitto     # Configuração do broker (IPv4 e IPv6).
│   └── /tools         # iniciar.bat, parar.bat e simulate_station.py (estação virtual).
├── /esp32-esp8266     # Firmware do ESP32 (FreeRTOS), PlatformIO e simulação no Wokwi.
└── /schematics        # Diagramas eletrônicos (esquema do circuito, tabela de ligações e Wokwi).
```

## Requisitos
- Windows com **Python 3.12** (testado nele).
- **Mosquitto** no PC: `winget install EclipseFoundation.Mosquitto`. Sem ele, o `iniciar.bat` usa um broker em Python (amqtt), instalado sozinho na primeira vez.
- **VS Code com PlatformIO** para gravar o firmware.
- Placa **ESP32 DevKit V1** montada como em `schematics/LIGACOES.md`.

## Rodando o sistema
1. Configure o Wi-Fi da placa: copie `esp32-esp8266/include/secrets.example.h` para `secrets.h` e preencha o nome e a senha da rede (**o `secrets.h` não vai para o git**). A rede precisa ser **2,4 GHz**.
2. Grave o firmware (ver [Firmware](#firmware)).
3. Rode `applications\tools\iniciar.bat`. Ele liga o broker e o servidor e abre o painel em http://127.0.0.1:8000. `parar.bat` desliga tudo.
4. Ligue a placa na mesma rede do PC. Ela **acha o servidor sozinha** (aviso UDP na porta 47474), sem gravar IP no firmware.

As leituras ficam em `applications/backend/antecedengue.db` (fora do git). O link "Baixar dados (CSV)" do painel exporta tudo, com o atraso de cada leitura.

### Na apresentação
- O PC precisa ficar ligado com o `iniciar.bat` aberto: a placa mede e acende o semáforo sozinha, mas quem guarda os dados e mostra o painel é o servidor.
- Placa, PC e celular na **mesma rede**. No celular, o painel abre em `http://IP-do-PC:8000` (o IP aparece no `ipconfig`).
- Evite redes com página de login (o ESP32 não passa por ela). Dá para cadastrar até três redes no `secrets.h` (`WIFI_SSID2`, `WIFI_SSID3`); a placa tenta uma de cada vez.
- O botão **"Modo apresentação"** do painel deixa a tela limpa para projetar.

## Alertas no celular (bônus)
Copie `applications/backend/.env.example` para `.env` (fica fora do git) e preencha o que for usar. O servidor lê o arquivo ao iniciar.

- **ntfy** (sem conta): escolha um nome difícil de adivinhar em `NTFY_TOPIC`, instale o app ntfy e assine o mesmo nome.
- **Telegram**:
  1. No Telegram, fale com o **@BotFather**, mande `/newbot` e copie o token para `TELEGRAM_TOKEN`.
  2. Abra a conversa com o seu bot e mande qualquer mensagem.
  3. Abra `https://api.telegram.org/bot<TOKEN>/getUpdates` no navegador e copie o número em `"chat":{"id":...}` para `TELEGRAM_CHAT_ID`. Para avisar um grupo, adicione o bot ao grupo, mande uma mensagem lá e use o id do grupo (começa com `-`).
- **E-mail** (opcional, ainda não testado com envio real): campos `SMTP_*` e `ALERT_EMAIL_TO`.

O botão **"Mandar aviso de teste"** do painel confere se os canais estão funcionando. **Nunca publique o `.env`**: o token do Telegram dá controle do bot.

## IPv6
- O broker escuta em IPv4 e IPv6 (`[::]:1883`), o servidor fala com ele por `::1` e o painel atende em `http://[::1]:8000`.
- Com o ambiente `devkit_ipv6`, a placa recebe o IPv6 do PC no aviso UDP e conecta por ele (endereço `fe80::` com a zona da interface). Se o IPv6 falhar, usa IPv4 para não parar de enviar e tenta voltar ao IPv6 a cada 2 minutos.
- O selo no topo do painel mostra se a placa e o servidor estão em IPv4 ou IPv6. Provas em `docs/TESTES.md` e `docs/evidencias/dashboard-placa-ipv6.png`.

## Firmware
| Ambiente | Para quê | Comando |
|---|---|---|
| `devkit_ipv6` | **Placa do grupo, com IPv6 (usar na apresentação).** arduino-esp32 3.1.3 | `pio run -d esp32-esp8266 -e devkit_ipv6 -t upload` |
| `devkit` | Mesma montagem, com arduino-esp32 2.0.17 (MQTT só em IPv4) | `pio run -d esp32-esp8266 -e devkit -t upload` |
| `wokwi` | Simulação no VS Code (DHT22 e botão de chuva) | `pio run -d esp32-esp8266 -e wokwi` |

Monitor serial: `pio device monitor -d esp32-esp8266 -b 115200`.

**Simulação no Wokwi:** compile o `wokwi`, abra `esp32-esp8266/` no VS Code com a extensão Wokwi Simulator e clique em ▶ no `diagram.json`. A simulação publica no broker público `broker.hivemq.com`; para ver no painel, rode o servidor com `MQTT_HOST=broker.hivemq.com`.

## Sem a placa
```bash
cd applications/backend && pip install -r requirements.txt && python main.py   # painel em http://127.0.0.1:8000
python applications/tools/simulate_station.py --station rec02 --interval 3      # estação virtual
python applications/tools/simulate_station.py --host ::1 --station rec02        # a mesma, por IPv6
```
Os arquivos `docker-compose.yml` e `docker-compose.ipv6.yml` existem, mas **ainda não foram validados** (ver `docs/TESTES.md`).

## Testes
```bash
cd applications/backend && pip install pytest httpx && pytest -q   # 25 testes
```
O GitHub Actions roda esses testes e compila os ambientes `wokwi` e `devkit` a cada push.

## Branches
| Branch | Conteúdo |
|---|---|
| `main` | Versão final entregue em 03/12 (relatório, firmware, servidor e painel). |
| `entrega-final` | Branch de trabalho da entrega final; hoje igual ao `main`. |
| `entrega-1-checkpoint` | Histórico do Check Point (17/11), com a montagem antiga na placa Wisdom. |

## Status
Falta só a parte física da versão final: passar a montagem da protoboard para uma caixa de papelão já montada e soldar os fios, para a apresentação na Tech Design.

O que foi validado de verdade (e o que não foi) está em [`docs/TESTES.md`](docs/TESTES.md). Histórico das montagens anteriores (placa Wisdom, LED RGB) em [`schematics/LIGACOES.md`](schematics/LIGACOES.md); o estado do Check Point fica no branch `entrega-1-checkpoint` (ver [Branches](#branches)).
