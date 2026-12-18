// Arquivo: SerialCom.cpp
#include "SerialCom.h"

// ---------------------------------------------------------
// Construtor: Configura pinos, estados e zera os buffers
// ---------------------------------------------------------
SerialCom::SerialCom(int rx, int tx) {
    pinRx = rx;
    pinTx = tx;
    
    pinMode(pinTx, OUTPUT);
    digitalWrite(pinTx, HIGH); // Estado de repouso da serial é HIGH (1)
    
    pinMode(pinRx, INPUT_PULLUP); // Garante nível HIGH se o jumper soltar
    
    txState = TX_IDLE;
    rxState = RX_IDLE;
    
    // Zera os índices dos buffers circulares de memória
    headTx = 0; tailTx = 0;
    headRx = 0; tailRx = 0;
}

// ---------------------------------------------------------
// (b) Enviar: Enfileira a String do PC no buffer rápido do Timer
// ---------------------------------------------------------
void SerialCom::enviar(String mensagem) {
    for (int i = 0; i < mensagem.length(); i++) {
        int nextHead = (headTx + 1) % 64; // Lógica do buffer circular
        if (nextHead != tailTx) {         // Se o buffer não estiver cheio
            bufferTx[headTx] = mensagem[i];
            headTx = nextHead;
        }
    }
}

// ---------------------------------------------------------
// (a) Receber: Retira tudo do buffer rápido e monta a String
// ---------------------------------------------------------
String SerialCom::receber() {
    String mensagem = "";
    while (tailRx != headRx) { // Enquanto houver dados na fila
        mensagem += bufferRx[tailRx];
        tailRx = (tailRx + 1) % 64;
    }
    return mensagem;
}

// ---------------------------------------------------------
// (c) Processar TX: Máquina de estados executada pelo Timer 1
// ---------------------------------------------------------
void SerialCom::processarTx() {
    switch (txState) {
        case TX_IDLE:
            if (tailTx != headTx) { // Se tem algo na fila para enviar
                txChar = bufferTx[tailTx];      
                tailTx = (tailTx + 1) % 64;     
                txState = TX_START;        
            } else {
                digitalWrite(pinTx, HIGH); // Garante o repouso
            }
            break;
            
        case TX_START:
            digitalWrite(pinTx, LOW);      // Envia o Start Bit (0)
            txBitCount = 0;                
            txState = TX_DATA;
            break;
            
        case TX_DATA:
            {
                // Extrai o bit atual do caractere (LSB primeiro)
                int bitValue = (txChar >> txBitCount) & 0x01;
                digitalWrite(pinTx, bitValue);
                
                txBitCount++;
                if (txBitCount >= 8) {
                    txState = TX_STOP; // Já enviou os 8 bits
                }
            }
            break;
            
        case TX_STOP:
            digitalWrite(pinTx, HIGH);     // Envia o Stop Bit (1)
            txState = TX_IDLE;             
            break;
    }
}

// ---------------------------------------------------------
// (d) Processar RX: Máquina de estados executada pelo Timer 2
// ---------------------------------------------------------
void SerialCom::processarRx() {
    int leitura = digitalRead(pinRx);
    
    switch (rxState) {
        case RX_IDLE:
            // Sincronismo perfeito: ao ler o LOW (Start Bit), 
            // já se prepara para ler os dados no próximo tique exato!
            if (leitura == LOW) { 
                rxChar = 0;
                rxBitCount = 0;
                rxState = RX_DATA; 
            }
            break;
            
        case RX_DATA:
            // Se a leitura for HIGH (1), escreve '1' na posição correspondente
            if (leitura == HIGH) {
                rxChar |= (1 << rxBitCount); 
            }
            
            rxBitCount++;
            if (rxBitCount >= 8) {
                rxState = RX_STOP; 
            }
            break;
            
        case RX_STOP:
            // Terminou de ler, salva o caractere no buffer circular
            {
                int nextHead = (headRx + 1) % 64;
                if (nextHead != tailRx) { // Se o buffer não estiver cheio
                    bufferRx[headRx] = rxChar;
                    headRx = nextHead;
                }
            }
            rxState = RX_IDLE; // Volta a procurar por novos Start Bits
            break;
    }
}