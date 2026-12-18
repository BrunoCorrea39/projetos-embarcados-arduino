#define USE_TIMER_1     true
#define USE_TIMER_2     true

#include "TimerInterrupt.h"
#include "SerialCom.h" 

SerialCom meuCom(8, 9); 

void Timer1_ISR() {
  meuCom.processarTx(); 
}

void Timer2_ISR() {
  meuCom.processarRx(); 
}

void setup() {
  Serial.begin(115200); 
  
  ITimer1.init();
  ITimer2.init();

  // 1. Iniciamos o TX a 1200 Hz
  ITimer1.attachInterrupt(300, Timer1_ISR);

  // 2. O PULO DO GATO: Atrasamos o Arduino em exatos 416 microssegundos (metade de 1 bit)
  // Isso faz o RX ler o sinal elétrico sempre no MEIO do pulso, fugindo dos ruídos!
  delayMicroseconds(1666);
  
  // 3. Iniciamos o RX
  ITimer2.attachInterrupt(300, Timer2_ISR);
  
  Serial.println("--- Sistema Iniciado! Aguardando mensagem... ---");
}

String mensagemCompleta = "";
unsigned long tempoUltimoCaractere = 0;

void loop() {
  // LÊ DO PC E ENVIA PARA O JUMPER
  if (Serial.available() > 0) {
    String doPC = Serial.readString();
    doPC.trim(); // Arranca o "\r\n" (Enter) para não gerar o '' no final

    if (doPC.length() > 0) {
        Serial.print("Enviado: ");
        Serial.println(doPC);
        meuCom.enviar(doPC); 
    }
  }

  // RECEBE DO JUMPER
  String recebido = meuCom.receber();
  if (recebido.length() > 0) {
    mensagemCompleta += recebido; // Acumula as letras
    tempoUltimoCaractere = millis(); // Marca a hora que a última letra chegou
  }

  // Se temos texto acumulado E já se passaram 50ms desde a última letra, a palavra acabou!
  if (mensagemCompleta.length() > 0 && (millis() - tempoUltimoCaractere > 50)) {
    Serial.print("Recebido: ");
    Serial.println(mensagemCompleta);
    mensagemCompleta = ""; // Limpa para a próxima palavra
  }
}