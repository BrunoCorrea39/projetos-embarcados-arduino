# Projetos de sistemas embarcados — Arduino, FreeRTOS e máquinas de estado

> 🇬🇧 [English summary below](#english-summary)

Três projetos de firmware em C/C++ para Arduino feitos nas disciplinas de Sistemas Embarcados e Sistemas Microcontrolados (Engenharia de Computação, UTFPR Apucarana).

![C++](https://img.shields.io/badge/C++-Arduino-00979D?logo=arduino&logoColor=white)
![FreeRTOS](https://img.shields.io/badge/FreeRTOS-RTOS-2E8B57)
![I2C](https://img.shields.io/badge/I2C-mestre%2Fescravo-lightgrey)
![FSM](https://img.shields.io/badge/máquinas_de_estado-FSM-blue)

| Projeto | Destaques |
| --- | --- |
| [💣 Desarme a bomba](#-desarme-a-bomba) | jogo físico com dois Arduinos Mega, FreeRTOS, comunicação I2C mestre/escravo e máquina de estados do jogo |
| [⏰ Rádio-relógio](#-rádio-relógio-evolução-em-3-laboratórios) | o mesmo sistema reescrito três vezes: interrupções de timer, máquinas de estado e FreeRTOS |
| [🚗 Sistema automotivo](#-sistema-automotivo) | painel de carro no Arduino Mega com RFID, RTC, sensores, servos e app via Bluetooth |

---

## 💣 Desarme a bomba

Jogo inspirado em *Keep Talking and Nobody Explodes*: o jogador tem 120 s para desarmar os três módulos físicos seguindo um manual, e um erro faz a bomba explodir.

- **Arduino 1 (mestre):** roda **FreeRTOS** com três tarefas de prioridades diferentes: `TaskTimer` (contagem regressiva), `TaskModulo1` (sequência de botões) e `TaskComunicacao` (mestre I2C). A **máquina de estados** do jogo passa por `INIT → GAMEPLAY → VITÓRIA / GAME OVER`. O LCD 20×4 mostra o tempo, os erros e um número de série gerado a cada partida, do qual dependem as regras dos módulos.
- **Arduino 2 (escravo I2C, endereço 0x08):** módulo de **fios** (qual cortar depende do número de série) e módulo de **joystick** (direções calculadas a partir das respostas enviadas pelo mestre). Ele recebe as soluções da partida e devolve o status de cada módulo por I2C.
- Buzzer com um bipe a cada segundo e alarme contínuo na explosão, e reinício pelo botão Start.

Código: [`desarme-a-bomba/`](desarme-a-bomba).

## ⏰ Rádio-relógio (evolução em 3 laboratórios)

Um rádio-relógio programável (HH:MM:SS, alarme, ajuste por joystick e botão), implementado em três arquiteturas diferentes para comparar as abordagens:

1. **[Lab 1 — comunicação serial por interrupção de timer](radio-relogio/lab1_serial_timer):** biblioteca `SerialCom` própria, com buffers circulares e máquinas de estado, sincronizada por interrupções de timer.
2. **[Lab 2 — máquinas de estado (super-loop)](radio-relogio/lab2_maquina_de_estados):** classes `Button` (debounce com FSM e detecção de toque curto e longo), `Joystick` (conversão analógico → eventos com histerese), `Clock` e `Siren`, coordenadas por uma FSM principal (`SHOW_CLOCK`, `SET_CLOCK_HH/MM/SS`, `SET_ALARM_HH/MM/SS`, `ALARM_RINGING`).
3. **[Lab 3 — FreeRTOS](radio-relogio/lab3_freertos):** o mesmo sistema migrado para quatro tarefas (`TaskInput`, `TaskUI`, `TaskClock`, `TaskSiren`) que se comunicam por uma **fila de eventos** e um **semáforo binário** do alarme. Também foi necessário mitigar ruído elétrico (EMI) que o buzzer causava na protoboard.

## 🚗 Sistema automotivo

Simulação do painel de um carro num **Arduino Mega 2560**: setas, alerta, freio, ré e farol controlados por DIP switches; limpador de para-brisa com servo acionado pelo sensor de umidade **DHT11**; trava da porta com servo liberada por cartão **RFID (MFRC522)**; relógio **RTC DS3231** (com um modo de teste que acelera o tempo); **LCD** com o estado do veículo; e controle e monitoramento por um app de celular via **Bluetooth** (`Serial1`).

Código: [`sistema-automotivo/`](sistema-automotivo).

---

## Como compilar

Arduino IDE 2 ou PlatformIO. Bibliotecas usadas: `Arduino_FreeRTOS`, `LiquidCrystal`, `Wire`, `TimerInterrupt`, `MFRC522`, `DHT sensor library`, `RTClib` e `Servo`. Cada pasta com `.ino` abre como um sketch.

## Autoria

Bruno Correa Borges Silva ([@BrunoCorrea39](https://github.com/BrunoCorrea39)). Os laboratórios do rádio-relógio foram feitos em dupla com Rafael Ribas de Lima, e o sistema automotivo em dupla com Thomaz Maldonado Bonfim.

---

## English summary

Arduino firmware projects in C/C++: (1) a *Keep Talking and Nobody Explodes*-style bomb defusal game on two Arduino Megas, with FreeRTOS tasks on the master, I2C master/slave communication and a game state machine; (2) an alarm clock rebuilt three times, with timer interrupts and circular buffers, then a super-loop of finite state machines (debounced buttons, joystick events), then FreeRTOS tasks with an event queue and a binary semaphore; (3) a car dashboard on an Arduino Mega with RFID door lock, humidity-driven wiper servo, RTC, LCD and a Bluetooth phone app.
