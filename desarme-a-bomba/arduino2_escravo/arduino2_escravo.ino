#include <Arduino.h>
#include <Wire.h>

// --- PINAGEM ARDUINO 2 ---
const int LED_VERDE = 38;
const int LED_VERMELHO = 39;
const int FIOS[4] = {22, 23, 24, 25}; 
bool fioCortadoAnterior[4] = {false, false, false, false};
int fioCorretoParaCortar = 1; 

// ADICIONADO: Declarando a variável que estava faltando
bool mod2Resolvido = false; 

// Módulo 3 (Joystick)
const int PIN_X = A0;
const int PIN_Y = A1;
const int PIN_SW = 8;
bool mod3Resolvido = false;

// Respostas lógicas corretas calculadas do Joystick
int contaX_Correta = 0; 
int contaY_Correta = 0; 
int escolhaX = -1;
int escolhaY = -1;
int travaEscolhaX = -1; 
int travaEscolhaY = -1;

volatile char comandoI2C = ' ';
char respostaI2C = '0'; 
volatile char codDirecao = 0x00; 

unsigned long tempoLedVerde = 0;
bool acenderVerdeTimer = false;

void resetModulos();
void receiveEvent(int howMany);
void requestEvent();

void setup() {
  Wire.begin(0x08); 
  Wire.onReceive(receiveEvent);
  Wire.onRequest(requestEvent);
  
  Serial.begin(9600); // Para você monitorar as tensões do Joystick se necessário
  
  pinMode(LED_VERDE, OUTPUT);
  pinMode(LED_VERMELHO, OUTPUT);
  pinMode(PIN_SW, INPUT_PULLUP);
  
  for(int i=0; i<4; i++) {
    pinMode(FIOS[i], INPUT_PULLUP);
  }
  resetModulos();
}

void loop() {
  // Desliga o LED Verde após 1 segundo
  if (acenderVerdeTimer && (millis() - tempoLedVerde > 1000)) {
    digitalWrite(LED_VERDE, LOW);
    acenderVerdeTimer = false;
  }

  if (comandoI2C == 'R') {
    resetModulos();
    comandoI2C = ' ';
    delay(200); 
    return;
  } else if (comandoI2C == 'S') {
    digitalWrite(LED_VERDE, HIGH);
    tempoLedVerde = millis();
    acenderVerdeTimer = true;
    comandoI2C = ' ';
  }

  // --- LÓGICA DO MÓDULO 2 (FIOS) ---
  if (!mod2Resolvido) {
    for (int i = 0; i < 4; i++) {
      if (digitalRead(FIOS[i]) == HIGH && !fioCortadoAnterior[i]) {
        delay(50); 
        if (digitalRead(FIOS[i]) == HIGH) {
          fioCortadoAnterior[i] = true;
          if (i == fioCorretoParaCortar) {
            mod2Resolvido = true;
            respostaI2C = '2'; 
            digitalWrite(LED_VERDE, HIGH);
            tempoLedVerde = millis();
            acenderVerdeTimer = true;
          } else {
            mod2Resolvido = true; 
            respostaI2C = 'F'; 
            digitalWrite(LED_VERMELHO, HIGH);
          }
        }
      }
    }
  }

  // --- LÓGICA DO MÓDULO 3 (JOYSTICK REVISADO - DIREÇÃO PERSISTENTE) ---
  if (!mod3Resolvido) {
    int valorX = analogRead(PIN_X);
    int valorY = analogRead(PIN_Y);

    // Só atualiza a trava se o movimento for real (fora da zona morta)
    // Se voltar para o centro, o código NÃO mexe na variável, mantendo o texto na tela!
    if (valorX > 750) { travaEscolhaX = 1; }      // Esquerda física -> Direita Lógica (D)
    else if (valorX < 250) { travaEscolhaX = 0; } // Direita física -> Esquerda Lógica (E)

    if (valorY > 750) { travaEscolhaY = 1; }      // Cima
    else if (valorY < 250) { travaEscolhaY = 0; } // Baixo

    // Montagem da Bitmask baseada no estado travado de forma persistente
    codDirecao = 0x00;
    if (travaEscolhaX == 0) codDirecao |= 0x01; // Bit Direita
    if (travaEscolhaX == 1) codDirecao |= 0x02; // Bit Esquerda
    if (travaEscolhaY == 1) codDirecao |= 0x04; // Bit Cima
    if (travaEscolhaY == 0) codDirecao |= 0x08; // Bit Baixo

    escolhaX = travaEscolhaX;
    escolhaY = travaEscolhaY;

    // Clique do botão de validação (compara os valores que ficaram salvos/travados)
    if (digitalRead(PIN_SW) == LOW) {
      delay(60); 
      if (digitalRead(PIN_SW) == LOW) {
        // Só valida se o jogador tiver feito uma escolha em ambos os eixos antes de clicar
        if (escolhaX != -1 && escolhaY != -1) { 
          if (escolhaX == contaX_Correta && escolhaY == contaY_Correta) {
            mod3Resolvido = true;
            respostaI2C = '3'; 
            digitalWrite(LED_VERDE, HIGH);
            tempoLedVerde = millis();
            acenderVerdeTimer = true;
          } else {
            mod3Resolvido = true; 
            respostaI2C = 'E'; 
            digitalWrite(LED_VERMELHO, HIGH);
          }
        }
        while(digitalRead(PIN_SW) == LOW);
      }
    }
  }
}

void resetModulos() {
  mod2Resolvido = false;
  mod3Resolvido = false;
  respostaI2C = '0';
  codDirecao = 0x00;
  escolhaX = -1;
  escolhaY = -1;
  travaEscolhaX = -1;
  travaEscolhaY = -1;
  acenderVerdeTimer = false;
  digitalWrite(LED_VERDE, LOW);
  digitalWrite(LED_VERMELHO, LOW);
  
  delay(50);
  for(int i=0; i<4; i++) {
    fioCortadoAnterior[i] = (digitalRead(FIOS[i]) == HIGH);
  }
}

void receiveEvent(int howMany) {
  if (Wire.available()) {
    comandoI2C = Wire.read();
    if (comandoI2C == 'R' && Wire.available() >= 2) {
      fioCorretoParaCortar = Wire.read(); 
      contaX_Correta = Wire.read(); 
      contaY_Correta = Wire.read(); 
    }
  }
}

void requestEvent() {
  Wire.write(respostaI2C);
  Wire.write(codDirecao);
  
  if (respostaI2C == 'E' || respostaI2C == 'S' || respostaI2C == '2' || respostaI2C == '3' || respostaI2C == 'F') {
    respostaI2C = '0'; 
  }
}