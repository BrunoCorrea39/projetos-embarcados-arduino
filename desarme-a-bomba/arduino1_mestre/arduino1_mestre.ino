#include <Arduino.h>
#include <Arduino_FreeRTOS.h>
#include <queue.h>
#include <LiquidCrystal.h>
#include <Wire.h>

// --- PINAGEM ARDUINO 1 ---
const int PIN_START_RESET = 53;
const int PIN_BUZZER = 6;
const int BTN_MOD1[4] = {22, 23, 24, 25}; 
const int LED_AMARELO = 41;
const int LED_BRANCO = 40;
const int LED_AZUL = 39;

// Display LCD 20x4 único (RS, E, D4, D5, D6, D7)
LiquidCrystal lcd(12, 11, 5, 4, 3, 2);

// --- ESTADOS GLOBAL DA BOMBA ---
enum EstadoBomba { ESTADO_INIT, ESTADO_GAMEPLAY, ESTADO_VICTORIA, ESTADO_GAME_OVER };
EstadoBomba estadoAtual = ESTADO_INIT;

// --- VARIÁVEIS DINÂMICAS DE JOGO ---
int tempoRestante = 120; 
char numeroSerial[7] = "------"; 
int senhaCorretaMod1[4] = {1, 2, 3, 4}; 
int passoAtualMod1 = 0;
int ultimoBotaoApertado = 0;

int modulosResolvidos = 0;
int errosCometidos = 0;
bool jogoAtivo = false;

// Variáveis da Conta Aleatória (Módulo 3)
int m3Num1 = 0, m3Num2 = 0;
int m3Resultado = 0;
char m3LetraCorrespondente = 'A';

String stringMod1 = "M1: Esperando...  ";
String stringMod2 = "M2: Fios Intactos ";
String stringMod3 = "M3: X:- Y:-       ";

void TaskTimer(void *pvParameters);
void TaskModulo1(void *pvParameters);
void TaskComunicacao(void *pvParameters);
void gerarConfiguracaoAleatoria();

void setup() {
  Wire.begin(); 
  Serial.begin(9600);
  lcd.begin(20, 4);
  randomSeed(analogRead(A5)); 

  pinMode(PIN_START_RESET, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(LED_AMARELO, OUTPUT);
  pinMode(LED_BRANCO, OUTPUT);
  pinMode(LED_AZUL, OUTPUT);
  
  for(int i=0; i<4; i++) {
    pinMode(BTN_MOD1[i], INPUT_PULLUP);
  }

  xTaskCreate(TaskTimer, "Timer", 160, NULL, 3, NULL);
  xTaskCreate(TaskModulo1, "Mod1", 160, NULL, 2, NULL);
  xTaskCreate(TaskComunicacao, "I2C_Master", 160, NULL, 1, NULL);
}

void loop() {
  // Fica vazio no FreeRTOS
}

// --- GERAÇÃO DE PARAMETROS ALEATÓRIOS DO JOGO ---
void gerarConfiguracaoAleatoria() {
  bool amarelo = random(0, 2);
  bool branco = random(0, 2);
  bool azul = random(0, 2);
  digitalWrite(LED_AMARELO, amarelo);
  digitalWrite(LED_BRANCO, branco);
  digitalWrite(LED_AZUL, azul);

  const char caracteres[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  for(int i = 0; i < 6; i++) {
    numeroSerial[i] = caracteres[random(0, 36)];
  }
  numeroSerial[6] = '\0';

  // Configuração Módulo 1
  if (amarelo && azul && !branco) { 
    senhaCorretaMod1[0] = 1; senhaCorretaMod1[1] = 3; senhaCorretaMod1[2] = 4; senhaCorretaMod1[3] = 2;
  } else if (branco && !amarelo) { 
    senhaCorretaMod1[0] = 4; senhaCorretaMod1[1] = 1; senhaCorretaMod1[2] = 3; senhaCorretaMod1[3] = 2;
  } else if (amarelo && branco && azul) { 
    senhaCorretaMod1[0] = 2; senhaCorretaMod1[1] = 4; senhaCorretaMod1[2] = 1; senhaCorretaMod1[3] = 3;
  } else if (!amarelo && !branco && azul) {
    senhaCorretaMod1[0] = 3; senhaCorretaMod1[1] = 4; senhaCorretaMod1[2] = 2; senhaCorretaMod1[3] = 1;
  } else if (amarelo && branco && !azul) {
    senhaCorretaMod1[0] = 2; senhaCorretaMod1[1] = 3; senhaCorretaMod1[2] = 4; senhaCorretaMod1[3] = 1;
  } else { 
    senhaCorretaMod1[0] = 1; senhaCorretaMod1[1] = 2; senhaCorretaMod1[2] = 3; senhaCorretaMod1[3] = 4;
  }

  // Lógica Dinâmica do Módulo 2 (Fios) baseado no manual
  char ultimoChar = numeroSerial[5];
  bool ehDigito = (ultimoChar >= '0' && ultimoChar <= '9');
  bool ehImpar = ehDigito && ((ultimoChar - '0') % 2 != 0);
  bool ehPar = ehDigito && ((ultimoChar - '0') % 2 == 0);
  bool ehLetra = (ultimoChar >= 'A' && ultimoChar <= 'Z');

  byte solucaoFio = 1; 
  if (amarelo && ehImpar) solucaoFio = 0;      
  else if (branco && ehLetra) solucaoFio = 3;  
  else if (ehPar) solucaoFio = 2;              

  // Módulo 3
  m3Num1 = random(5, 25);
  m3Num2 = random(5, 25);
  m3Resultado = m3Num1 + m3Num2;
  int indiceLetra = m3Resultado % 26;
  if (indiceLetra == 0) indiceLetra = 26; 
  m3LetraCorrespondente = (char)('A' + (indiceLetra - 1));

  byte solucaoX = (m3Resultado % 2 == 0) ? 0 : 1; 
  byte solucaoY = 0; 
  for (int i = 0; i < 6; i++) {
    if (numeroSerial[i] == m3LetraCorrespondente) {
      solucaoY = 1; 
      break;
    }
  }

  // Transmite gabarito completo para o Arduino 2
  Wire.beginTransmission(0x08);
  Wire.write('R');        
  Wire.write(solucaoFio); 
  Wire.write(solucaoX);   
  Wire.write(solucaoY);   
  Wire.endTransmission();
}

// --- TASK 1: TIMING E RENDERIZAÇÃO ---
void TaskTimer(void *pvParameters) {
  (void) pvParameters;
  TickType_t xLastWakeTime = xTaskGetTickCount();

  for (;;) {
    if (digitalRead(PIN_START_RESET) == LOW) {
      vTaskDelay(pdMS_TO_TICKS(50)); 
      if (digitalRead(PIN_START_RESET) == LOW) {
        
        // CORREÇÃO DA JOGABILIDADE: Se a bomba explodiu ou foi desarmada, volta primeiro para a tela inicial
        if (estadoAtual == ESTADO_GAME_OVER || estadoAtual == ESTADO_VICTORIA) {
          estadoAtual = ESTADO_INIT;
          jogoAtivo = false;
          digitalWrite(PIN_BUZZER, LOW);
          
          // Manda comando de reset pro Arduino 2 limpar os módulos dele também
          Wire.beginTransmission(0x08);
          Wire.write('R'); 
          Wire.endTransmission();
        } 
        // Se já estava na tela inicial, aí sim inicia uma nova partida sorteada
        else if (estadoAtual == ESTADO_INIT) {
          tempoRestante = 120;
          modulosResolvidos = 0;
          errosCometidos = 0;
          passoAtualMod1 = 0;
          ultimoBotaoApertado = 0;
          stringMod1 = "M1: Iniciado (0/4)";
          stringMod2 = "M2: Fios Intactos ";
          
          gerarConfiguracaoAleatoria(); 
          
          vTaskDelay(pdMS_TO_TICKS(300)); 
          estadoAtual = ESTADO_GAMEPLAY;
          jogoAtivo = true;
        } 
        // Se apertar o botão durante a gameplay ativa, força o reset voltando pro início
        else if (estadoAtual == ESTADO_GAMEPLAY) {
          estadoAtual = ESTADO_INIT;
          jogoAtivo = false;
          digitalWrite(PIN_BUZZER, LOW);
          Wire.beginTransmission(0x08);
          Wire.write('R'); 
          Wire.endTransmission();
        }
        
        // Aguarda soltar o botão de start para evitar repetições bobas
        while(digitalRead(PIN_START_RESET) == LOW) { vTaskDelay(pdMS_TO_TICKS(10)); }
      }
    }

    lcd.clear();
    if (estadoAtual == ESTADO_INIT) {
      lcd.setCursor(0, 0); lcd.print("   BOMBA PRONTA   ");
      lcd.setCursor(0, 2); lcd.print("Aperte Start...");
      digitalWrite(LED_AMARELO, LOW);
      digitalWrite(LED_BRANCO, LOW);
      digitalWrite(LED_AZUL, LOW);
    } 
    else if (estadoAtual == ESTADO_GAMEPLAY) {
      lcd.setCursor(0, 0); lcd.print("T: ");
      lcd.print(tempoRestante / 60); lcd.print(":");
      if(tempoRestante % 60 < 10) lcd.print("0");
      lcd.print(tempoRestante % 60);
      lcd.print(" | S: "); lcd.print(numeroSerial);

      lcd.setCursor(0, 1); lcd.print(stringMod1);
      lcd.setCursor(0, 2); lcd.print(stringMod2);
      
      if (stringMod3 != "M3: DESARMADO [OK] ") {
         lcd.setCursor(0, 3); lcd.print(stringMod3);
         lcd.print(" C:"); lcd.print(m3Num1); lcd.print("+"); lcd.print(m3Num2);
      } else {
         lcd.setCursor(0, 3); lcd.print(stringMod3);
      }
      
      digitalWrite(PIN_BUZZER, HIGH);
      vTaskDelay(pdMS_TO_TICKS(40));
      digitalWrite(PIN_BUZZER, LOW);

      tempoRestante--;

      if (tempoRestante <= 0 || errosCometidos >= 1) {
        estadoAtual = ESTADO_GAME_OVER;
      }
      if (modulosResolvidos >= 3) {
        estadoAtual = ESTADO_VICTORIA;
      }
    } 
    else if (estadoAtual == ESTADO_GAME_OVER) {
      lcd.setCursor(0, 0); lcd.print("💥💥 EXPLOSAO! 💥💥");
      lcd.setCursor(0, 2); lcd.print("   MODULO VIOLADO   ");
      lcd.setCursor(0, 3); lcd.print("   GAME OVER !!     ");
      digitalWrite(PIN_BUZZER, HIGH); 
      jogoAtivo = false;
    } 
    else if (estadoAtual == ESTADO_VICTORIA) {
      lcd.setCursor(0, 1); lcd.print("  BOMBA DESARMADA  ");
      lcd.setCursor(0, 2); lcd.print("   PARABENS! UFA   ");
      digitalWrite(PIN_BUZZER, LOW);
      jogoAtivo = false;
    }

    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(1000));
  }
}

// --- TASK 2: OPERAÇÃO DO MÓDULO 1 ---
void TaskModulo1(void *pvParameters) {
  (void) pvParameters;
  bool mod1Resolvido = false;

  for (;;) {
    if (estadoAtual == ESTADO_GAMEPLAY && jogoAtivo && !mod1Resolvido) {
      for (int i = 0; i < 4; i++) {
        if (digitalRead(BTN_MOD1[i]) == LOW) { 
          vTaskDelay(pdMS_TO_TICKS(80)); 
          if (digitalRead(BTN_MOD1[i]) == LOW) {
            ultimoBotaoApertado = i + 1; 

            if (ultimoBotaoApertado == "senhaCorretaMod1"[passoAtualMod1] || ultimoBotaoApertado == senhaCorretaMod1[passoAtualMod1]) {
              passoAtualMod1++;
              stringMod1 = "M1: B" + String(ultimoBotaoApertado) + " OK (" + String(passoAtualMod1) + "/4)";
              if (passoAtualMod1 == 4) {
                mod1Resolvido = true;
                modulosResolvidos++;
                stringMod1 = "M1: DESARMADO [OK] ";
                
                Wire.beginTransmission(0x08);
                Wire.write('S');
                Wire.endTransmission();
              }
            } else {
              errosCometidos++; 
              stringMod1 = "M1: B" + String(ultimoBotaoApertado) + " VIOLADO!  ";
            }
            while(digitalRead(BTN_MOD1[i]) == LOW) { vTaskDelay(pdMS_TO_TICKS(10)); }
          }
        }
      }
    } else if (estadoAtual == ESTADO_INIT) {
      mod1Resolvido = false;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// --- TASK 3: COMUNICAÇÃO PROTOCOLO I2C ---
void TaskComunicacao(void *pvParameters) {
  (void) pvParameters;
  for (;;) {
    if (estadoAtual == ESTADO_GAMEPLAY && jogoAtivo) {
      Wire.requestFrom(0x08, 2);
      if (Wire.available() >= 2) {
        char statusModulo = Wire.read();
        char codDirecao = Wire.read();
        
        if (statusModulo == 'E') { 
          errosCometidos++;
        } else if (statusModulo == '2') {
          stringMod2 = "M2: DESARMADO [OK] ";
          modulosResolvidos++;
        } else if (statusModulo == '3') {
          stringMod3 = "M3: DESARMADO [OK] ";
          modulosResolvidos++;
        } else if (statusModulo == 'F') {
          stringMod2 = "M2: FIO ERRADO [X] ";
          errosCometidos++;
        }

        String dirX = "-";
        String dirY = "-";
        if ((codDirecao & 0x01) != 0) dirX = "D";
        if ((codDirecao & 0x02) != 0) dirX = "E";
        if ((codDirecao & 0x04) != 0) dirY = "C";
        if ((codDirecao & 0x08) != 0) dirY = "B";
        
        if (stringMod3 != "M3: DESARMADO [OK] " && estadoAtual == ESTADO_GAMEPLAY) {
          stringMod3 = "M3: X:" + dirX + " Y:" + dirY;
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(200)); 
  }
}