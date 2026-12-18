/*
  PROJETO: Sistema Automotivo Completo - VERSÃO MONITOR SERIAL
  PLACA: Arduino Mega 2560
  
  --- ATUALIZAÇÃO ---
  - Adicionado feedback completo no Monitor Serial (9600 baud).
  - Mostra Hora, Umidade e Mudanças de Estado dos equipamentos.
*/

// --- BIBLIOTECAS ---
#include <LiquidCrystal.h>
#include <Wire.h>
#include <Servo.h>
#include <SPI.h>
#include <MFRC522.h> 
#include <DHT.h>     
#include <RTClib.h>  

// --- PINOUT ---
#define PIN_PISCA_ESQ   2
#define PIN_PISCA_DIR   3
#define PIN_FREIO       4
#define PIN_RE          5
#define PIN_FAROL       6
#define PIN_SERVO_LIMP  7 
#define PIN_SERVO_TRAVA 8 

#define PIN_DHT         A1 

// DIP SWITCH (INPUT_PULLUP)
#define DIP_SETA_ESQ    22 
#define DIP_SETA_DIR    23 
#define DIP_FREIO       24 
#define DIP_RE          25 
#define DIP_ALERTA      26 
#define DIP_MODO_TESTE  27 

// LCD PADRÃO
LiquidCrystal lcd(30, 31, 32, 33, 34, 35);

// RFID
#define SS_PIN          53
#define RST_PIN         49
MFRC522 rfid(SS_PIN, RST_PIN);

// RTC
RTC_DS3231 rtc;

// OUTROS
#define DHTTYPE DHT11
DHT dht(PIN_DHT, DHTTYPE);

// OBJETOS DOS SERVOS
Servo limpador;
Servo trava; 

// --- VARIÁVEIS GLOBAIS ---
unsigned long previousMillisPisca = 0;
bool estadoPisca = false;
bool chuvaDetectada = false;
float umidadeAtual = 0.0;

// Variáveis da Trava (Toggle)
bool portaAberta = false; 

// Variáveis de Tempo (Modo Teste)
int horaVirtual = 12;
unsigned long previousMillisRelogioVirtual = 0;
const int velocidadeTeste = 500; 

// Estado das Chaves
bool swSetaEsq = false;
bool swSetaDir = false;
bool swFreio = false;
bool swMarchaRe = false;
bool swAlerta = false;
bool swModoTeste = false; 

// Variáveis de Controle Bluetooth
bool btFarolOverride = false;
bool btAlertaOverride = false;    
bool btLimpadorOverride = false;  

// Controle de Texto do Display
String lastLine1 = ""; 
String lastLine2 = "";
String lastLine3 = "";

void setup() {
  Serial.begin(9600);   
  Serial1.begin(9600);
  
  // RFID Config
  pinMode(RST_PIN, OUTPUT);
  digitalWrite(RST_PIN, LOW); delay(100);
  digitalWrite(RST_PIN, HIGH); delay(100);
  
  SPI.begin();          
  Wire.begin();         
  
  rfid.PCD_Init();
  rfid.PCD_SetAntennaGain(rfid.RxGain_max);
  
  dht.begin();
  
  lcd.begin(20, 4); 

  // --- CONFIGURAÇÃO DOS SERVOS ---
  limpador.attach(PIN_SERVO_LIMP);
  limpador.write(0); 

  trava.attach(PIN_SERVO_TRAVA);
  trava.write(0); // Inicia trancada
  portaAberta = false;

  if (!rtc.begin()) { 
    lcd.print("Erro RTC!"); 
    Serial.println("ERRO CRITICO: Modulo RTC nao encontrado!");
  }
  if (rtc.lostPower()) { rtc.adjust(DateTime(F(__DATE__), F(__TIME__))); }

  // Pinos LEDs
  pinMode(PIN_PISCA_ESQ, OUTPUT);
  pinMode(PIN_PISCA_DIR, OUTPUT);
  pinMode(PIN_FREIO, OUTPUT);
  pinMode(PIN_RE, OUTPUT);
  pinMode(PIN_FAROL, OUTPUT);

  pinMode(DIP_SETA_ESQ, INPUT_PULLUP);
  pinMode(DIP_SETA_DIR, INPUT_PULLUP);
  pinMode(DIP_FREIO, INPUT_PULLUP);
  pinMode(DIP_RE, INPUT_PULLUP);
  pinMode(DIP_ALERTA, INPUT_PULLUP);
  pinMode(DIP_MODO_TESTE, INPUT_PULLUP);

  lcd.setCursor(0, 0); lcd.print("Sistema Iniciado");
  Serial.println("--- SISTEMA AUTOMOTIVO INICIADO ---");
  Serial.println("Monitorando sensores e comandos...");
  delay(1000);
  lcd.clear();
}

void loop() {
  // 1. MODO DE OPERAÇÃO
  swModoTeste = !digitalRead(DIP_MODO_TESTE); 
  
  // 2. TEMPO
  int horaAtual;
  int minutoAtual;
  
  if (swModoTeste) {
    if (millis() - previousMillisRelogioVirtual >= velocidadeTeste) {
      previousMillisRelogioVirtual = millis();
      horaVirtual++;
      if (horaVirtual > 23) horaVirtual = 0;
    }
    horaAtual = horaVirtual;
    minutoAtual = 0; 
  } else {
    DateTime agora = rtc.now();
    horaAtual = agora.hour();
    minutoAtual = agora.minute();
    horaVirtual = horaAtual; 
  }

  // 3. LEITURAS
  lerChavesDIP(); 
  lerBluetooth(); 
  
  processarAmbiente(horaAtual); 
  processarLuzes();                
  verificarRFID();
  
  atualizarDisplay(horaAtual, minutoAtual);
}

// --- FUNÇÕES ---

void lerChavesDIP() {
  swSetaEsq   = !digitalRead(DIP_SETA_ESQ);
  swSetaDir   = !digitalRead(DIP_SETA_DIR);
  swFreio     = !digitalRead(DIP_FREIO);
  swMarchaRe  = !digitalRead(DIP_RE);
  swAlerta    = !digitalRead(DIP_ALERTA);
}

void processarAmbiente(int hora) {
  bool horarioNoturno = (hora >= 18 || hora < 6);
  
  if (horarioNoturno || btFarolOverride) {
    digitalWrite(PIN_FAROL, HIGH);
  } else {
    digitalWrite(PIN_FAROL, LOW);
  }

  float leitura = dht.readHumidity();
  if (!isnan(leitura)) umidadeAtual = leitura;

  if (umidadeAtual > 50.0 || btLimpadorOverride) { 
    chuvaDetectada = true;
    static unsigned long lastWipe = 0;
    if (millis() - lastWipe > 1500) {
      limpador.write(180); delay(300); limpador.write(0);
      lastWipe = millis();
    }
  } else {
    chuvaDetectada = false;
    limpador.write(0);
  }
}

void processarLuzes() {
  digitalWrite(PIN_FREIO, swFreio ? HIGH : LOW);
  digitalWrite(PIN_RE, swMarchaRe ? HIGH : LOW);

  bool devePiscar = (swSetaEsq || swSetaDir || swAlerta || btAlertaOverride);
  bool estadoAtualPisca = false;

  if (devePiscar) {
    if (millis() - previousMillisPisca >= 400) { 
      previousMillisPisca = millis();
      estadoPisca = !estadoPisca;
    }
    estadoAtualPisca = estadoPisca;
  } else {
    estadoPisca = false;
  }

  if (swAlerta || btAlertaOverride) {
    digitalWrite(PIN_PISCA_ESQ, estadoAtualPisca);
    digitalWrite(PIN_PISCA_DIR, estadoAtualPisca);
  } else {
    digitalWrite(PIN_PISCA_ESQ, swSetaEsq && estadoAtualPisca);
    digitalWrite(PIN_PISCA_DIR, swSetaDir && estadoAtualPisca);
  }
}

void alternarTrava() {
  portaAberta = !portaAberta; 

  lcd.setCursor(0, 3);
  if (portaAberta) {
    trava.write(90); 
    lcd.print("Porta: ABERTA       ");
    Serial1.println("PORTA: ABERTA"); // App
    Serial.println("TRAVA: Destravada (Porta Aberta)"); // PC
  } else {
    trava.write(0);  
    lcd.print("Porta: TRANCADA     ");
    Serial1.println("PORTA: TRANCADA"); // App
    Serial.println("TRAVA: Trancada (Porta Fechada)"); // PC
  }
}

void destravarPorta() {
  alternarTrava();
}

void verificarRFID() {
  if ( ! rfid.PICC_IsNewCardPresent()) return;
  if ( ! rfid.PICC_ReadCardSerial()) return;

  String content= "";
  for (byte i = 0; i < rfid.uid.size; i++) {
     content.concat(String(rfid.uid.uidByte[i] < 0x10 ? " 0" : " "));
     content.concat(String(rfid.uid.uidByte[i], HEX));
  }
  content.toUpperCase();

  String meuCartao = "33 BD 84 1A"; 
  
  Serial.print("RFID Lido: ");
  Serial.println(content);

  if (content.substring(1) == meuCartao) { 
    Serial1.println("RFID: OK"); 
    Serial.println("ACESSO: Cartao Autorizado!");
    alternarTrava(); 
  } else {
    lcd.setCursor(0, 3);
    lcd.print("Acesso: NEGADO      ");
    Serial1.println("RFID: NEGADO");   
    Serial.println("ACESSO: Cartao Negado!");
    delay(1000); 
    
    lcd.setCursor(0, 3);
    if(portaAberta) lcd.print("Porta: ABERTA       ");
    else lcd.print("Porta: TRANCADA     ");
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

void lerBluetooth() {
  if (Serial1.available()) {
    char cmd = Serial1.read();
    
    Serial.print("CMD Bluetooth: "); // Mostra no PC qual letra chegou
    Serial.println(cmd);
    
    switch (cmd) {
      case 'F': 
        btFarolOverride = !btFarolOverride;
        if(btFarolOverride) { Serial1.println("FAROL: LIGADO"); Serial.println("APP: Farol Ligado"); }
        else { Serial1.println("FAROL: DESLIGADO"); Serial.println("APP: Farol Desligado"); }
        break;
        
      case 'A': 
        btAlertaOverride = !btAlertaOverride;
        if(btAlertaOverride) { Serial1.println("ALERTA: LIGADO"); Serial.println("APP: Alerta Ligado"); }
        else { Serial1.println("ALERTA: DESLIGADO"); Serial.println("APP: Alerta Desligado"); }
        break;
        
      case 'L': 
        btLimpadorOverride = !btLimpadorOverride;
        if(btLimpadorOverride) { Serial1.println("LIMPADOR: LIGADO"); Serial.println("APP: Limpador Ligado"); }
        else { Serial1.println("LIMPADOR: AUTO"); Serial.println("APP: Limpador Automatico"); }
        break;
        
      case 'T': 
        Serial1.println("PORTA: ACIONANDO...");
        Serial.println("APP: Comando de Porta recebido");
        alternarTrava();
        break;
    }
  }
}

void atualizarDisplay(int hora, int minuto) {
  // LINHA 0: HORA
  static int ultimoMinuto = -1;
  static int ultimaHora = -1;
  static bool ultimoModoTeste = false;

  if (minuto != ultimoMinuto || hora != ultimaHora || swModoTeste != ultimoModoTeste) {
    ultimoMinuto = minuto;
    ultimaHora = hora;
    ultimoModoTeste = swModoTeste;
    
    lcd.setCursor(0, 0);
    lcd.print("Hora: ");
    if(hora < 10) lcd.print("0");
    lcd.print(hora);
    lcd.print(":");
    if(minuto < 10) lcd.print("0");
    lcd.print(minuto);
    
    lcd.setCursor(15, 0); 
    if (swModoTeste) lcd.print(" TEST"); 
    else lcd.print(" REAL");
    
    // SERIAL: Imprime a hora nova no PC
    Serial.print("RELOGIO: ");
    if(hora < 10) Serial.print("0");
    Serial.print(hora);
    Serial.print(":");
    if(minuto < 10) Serial.print("0");
    Serial.println(minuto);
  }

  // LINHA 1: UMIDADE
  String txtUmidade = "Umidade Ar: " + String((int)umidadeAtual) + "%     ";
  if (txtUmidade != lastLine1) {
    lcd.setCursor(0, 1);
    lcd.print(txtUmidade);
    lastLine1 = txtUmidade;
    
    // SERIAL: Imprime umidade se mudou
    Serial.print("SENSOR: ");
    Serial.println(txtUmidade);
  }

  // LINHA 2: STATUS
  String txtStatus = "";
  
  if (swAlerta || btAlertaOverride) {
    txtStatus = "ALERTA LIGADO       ";
  } else if (swFreio) {
    txtStatus = "FREIO ACIONADO      ";
  } else if (swMarchaRe) {
    txtStatus = "MARCHA RE           ";
  } else if (swSetaEsq) {
    txtStatus = "SETA ESQUERDA       ";
  } else if (swSetaDir) {
    txtStatus = "SETA DIREITA        ";
  } else if (chuvaDetectada) {
    txtStatus = "CHUVA! LIMPADOR ON  ";
  } else {
    if (digitalRead(PIN_FAROL)) txtStatus = "FAROL: ACESO        ";
    else txtStatus = "SISTEMA OK          ";
  }

  if (txtStatus != lastLine2) {
    lcd.setCursor(0, 2);
    lcd.print(txtStatus);
    lastLine2 = txtStatus;
    
    // SERIAL: Imprime status do equipamento se mudou
    Serial.print("STATUS: ");
    Serial.println(txtStatus);
  }
}