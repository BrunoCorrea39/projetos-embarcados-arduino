#ifndef SERIALCOM_H
#define SERIALCOM_H

#include <Arduino.h>

enum TxState { TX_IDLE, TX_START, TX_DATA, TX_STOP };
enum RxState { RX_IDLE, RX_START, RX_DATA, RX_STOP };

class SerialCom {
  private:
    int pinRx;
    int pinTx;
    
    // Buffers estáticos super rápidos e seguros para interrupções
    volatile char bufferTx[64];
    volatile int headTx, tailTx;
    
    volatile char bufferRx[64];
    volatile int headRx, tailRx;
    
    TxState txState;
    char txChar;
    int txBitCount;
    
    RxState rxState;
    char rxChar;
    int rxBitCount;
    
  public:
    SerialCom(int rx, int tx);
    String receber();
    void enviar(String mensagem);
    void processarTx();
    void processarRx();
};

#endif