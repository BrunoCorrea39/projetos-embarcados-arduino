/*
 * ============================================================================
 *  Laboratório 2 - Alarme com Arduino utilizando Máquinas de Estados
 * ============================================================================
 *  Funcionalidade geral:
 *   - Conta o tempo atual (MM:SS) e permite ajustar via joystick + botão.
 *   - Permite configurar um horário de alarme (MM:SS).
 *   - Aciona o buzzer quando o horário atual atinge o horário do alarme.
 *
 *  Arquitetura:
 *   - Classe Button: leitura digital do botão do joystick com debouncing FSM.
 *   - Classe Joystick: leitura analógica dos eixos X/Y com debouncing FSM
 *     (converte sinais analógicos contínuos em eventos discretos UP/DOWN/
 *     LEFT/RIGHT, evitando repetição indesejada).
 *   - Classe Clock: relógio que avança MM:SS a cada 1000 ms via Timer1
 *     (interrupção por comparação, CTC mode), com FSM RUN/PAUSED.
 *   - Classe Siren: FSM IDLE/BEEPING que pulsa o buzzer enquanto ativa.
 *   - FSM principal no loop(): SHOW_CLOCK -> SET_CLOCK_MM -> SET_CLOCK_SS
 *     -> SET_ALARM_MM -> SET_ALARM_SS -> ALARM_RINGING -> SHOW_CLOCK.
 *
 *  Pinagem (Arduino UNO):
 *   - LCD 1602A: RS=12, E=11, D4=5, D5=4, D6=3, D7=2
 *     (V0 ligado ao potenciômetro B10K para contraste)
 *   - Joystick HW-504: VRx=A0, VRy=A1, SW=7
 *   - Buzzer: pino 6 (PWM)
 * ============================================================================
 */

#include <LiquidCrystal.h>

// --------- Pinos ---------
static const uint8_t PIN_LCD_RS = 12;
static const uint8_t PIN_LCD_E  = 11;
static const uint8_t PIN_LCD_D4 = 5;
static const uint8_t PIN_LCD_D5 = 4;
static const uint8_t PIN_LCD_D6 = 3;
static const uint8_t PIN_LCD_D7 = 2;

static const uint8_t PIN_JOY_X  = A0;
static const uint8_t PIN_JOY_Y  = A1;
static const uint8_t PIN_JOY_SW = 7;

static const uint8_t PIN_BUZZER = 6;

// --------- Constantes globais ---------
static const unsigned long DEBOUNCE_MS = 30;      // tempo de debounce do botão
static const unsigned long JOY_DEBOUNCE_MS = 120; // estabilização do joystick
static const unsigned long JOY_REPEAT_MS = 250;   // auto-repeat ao segurar
static const int JOY_THRESHOLD_HIGH = 800;        // limiar superior (10 bits)
static const int JOY_THRESHOLD_LOW  = 223;        // limiar inferior
static const int JOY_CENTER_HIGH = 600;           // histerese para retorno
static const int JOY_CENTER_LOW  = 423;

// =============================================================================
//  Classe Button - FSM de debouncing por software
// =============================================================================
class Button {
  public:
    enum Event { EV_NONE, EV_PRESSED, EV_RELEASED };

    void begin(uint8_t pin) {
      _pin = pin;
      pinMode(_pin, INPUT_PULLUP);
      _state = ST_RELEASED;
      _lastChange = 0;
    }

    // Atualiza a FSM e retorna o evento (chamada periódica no loop)
    Event update() {
      int reading = digitalRead(_pin);
      unsigned long now = millis();
      Event ev = EV_NONE;

      switch (_state) {
        case ST_RELEASED:
          if (reading == LOW) {
            _lastChange = now;
            _state = ST_DEBOUNCE_PRESS;
          }
          break;

        case ST_DEBOUNCE_PRESS:
          if (reading == HIGH) {
            _state = ST_RELEASED;
          } else if (now - _lastChange >= DEBOUNCE_MS) {
            _state = ST_PRESSED;
            ev = EV_PRESSED;
          }
          break;

        case ST_PRESSED:
          if (reading == HIGH) {
            _lastChange = now;
            _state = ST_DEBOUNCE_RELEASE;
          }
          break;

        case ST_DEBOUNCE_RELEASE:
          if (reading == LOW) {
            _state = ST_PRESSED;
          } else if (now - _lastChange >= DEBOUNCE_MS) {
            _state = ST_RELEASED;
            ev = EV_RELEASED;
          }
          break;
      }
      return ev;
    }

  private:
    enum State { ST_RELEASED, ST_DEBOUNCE_PRESS, ST_PRESSED, ST_DEBOUNCE_RELEASE };
    uint8_t _pin;
    State _state;
    unsigned long _lastChange;
};

// =============================================================================
//  Classe Joystick - FSM por eixo, converte valor analógico em eventos
//  discretos (UP/DOWN/LEFT/RIGHT) com debouncing e auto-repeat ao segurar.
// =============================================================================
class Joystick {
  public:
    enum Direction { DIR_NONE, DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT };

    void begin(uint8_t pinX, uint8_t pinY) {
      _pinX = pinX;
      _pinY = pinY;
      _stateX = AX_CENTER;
      _stateY = AX_CENTER;
      _tEdgeX = 0;
      _tEdgeY = 0;
      _tRepeatX = 0;
      _tRepeatY = 0;
    }

    // Lê os eixos e retorna a direção disparada nesta chamada (ou DIR_NONE).
    // Ambas as FSMs (X e Y) são sempre atualizadas para que nenhum eixo
    // fique "congelado" quando o outro tiver movimento.
    // Cada chamada retorna no máximo um evento (prioridade: Y sobre X).
    Direction update() {
      int x = analogRead(_pinX);
      int y = analogRead(_pinY);
      unsigned long now = millis();

      Direction evY = updateAxis(y, _stateY, _tEdgeY, _tRepeatY, now,
                                 DIR_UP, DIR_DOWN);
      Direction evX = updateAxis(x, _stateX, _tEdgeX, _tRepeatX, now,
                                 DIR_RIGHT, DIR_LEFT);
      return (evY != DIR_NONE) ? evY : evX;
    }

  private:
    enum AxisState { AX_CENTER, AX_DEBOUNCE_HIGH, AX_DEBOUNCE_LOW,
                     AX_HIGH, AX_LOW };
    uint8_t _pinX, _pinY;
    AxisState _stateX, _stateY;
    unsigned long _tEdgeX, _tEdgeY;
    unsigned long _tRepeatX, _tRepeatY;

    // FSM por eixo: detecta saída do centro com tempo de estabilização,
    // emite o evento na transição e re-emite a cada JOY_REPEAT_MS enquanto
    // permanece deslocado. Volta ao centro com histerese.
    Direction updateAxis(int v, AxisState& st, unsigned long& tEdge,
                         unsigned long& tRepeat, unsigned long now,
                         Direction dirHigh, Direction dirLow) {
      Direction ev = DIR_NONE;
      switch (st) {
        case AX_CENTER:
          if (v > JOY_THRESHOLD_HIGH) { st = AX_DEBOUNCE_HIGH; tEdge = now; }
          else if (v < JOY_THRESHOLD_LOW) { st = AX_DEBOUNCE_LOW; tEdge = now; }
          break;

        case AX_DEBOUNCE_HIGH:
          if (v <= JOY_THRESHOLD_HIGH) st = AX_CENTER;
          else if (now - tEdge >= JOY_DEBOUNCE_MS) {
            st = AX_HIGH;
            tRepeat = now;
            ev = dirHigh;
          }
          break;

        case AX_DEBOUNCE_LOW:
          if (v >= JOY_THRESHOLD_LOW) st = AX_CENTER;
          else if (now - tEdge >= JOY_DEBOUNCE_MS) {
            st = AX_LOW;
            tRepeat = now;
            ev = dirLow;
          }
          break;

        case AX_HIGH:
          if (v < JOY_CENTER_HIGH) {
            st = AX_CENTER;
          } else if (now - tRepeat >= JOY_REPEAT_MS) {
            tRepeat = now;
            ev = dirHigh;
          }
          break;

        case AX_LOW:
          if (v > JOY_CENTER_LOW) {
            st = AX_CENTER;
          } else if (now - tRepeat >= JOY_REPEAT_MS) {
            tRepeat = now;
            ev = dirLow;
          }
          break;
      }
      return ev;
    }
};

// =============================================================================
//  Classe Clock - relógio MM:SS (0..59:0..59) com FSM RUN/PAUSED.
//  O tick de 1s é gerado por interrupção do Timer1 (CTC mode).
// =============================================================================
class Clock {
  public:
    enum State { RUN, PAUSED };

    void begin() {
      _minutes = 0;
      _seconds = 0;
      _state = RUN;
    }

    void tick() { // chamado a cada 1s (pela ISR)
      if (_state != RUN) return;
      _seconds++;
      if (_seconds >= 60) {
        _seconds = 0;
        _minutes++;
        if (_minutes >= 60) _minutes = 0;
      }
    }

    void pause()  { _state = PAUSED; }
    void resume() { _state = RUN; }

    uint8_t minutes() const { return _minutes; }
    uint8_t seconds() const { return _seconds; }

    // Leitura atômica do par (minutos, segundos) para evitar inconsistência
    // caso a ISR dispare entre a leitura dos dois campos no loop principal.
    void readTime(uint8_t& m, uint8_t& s) const {
      uint8_t sreg = SREG;
      noInterrupts();
      m = _minutes;
      s = _seconds;
      SREG = sreg;
    }

    void setMinutes(uint8_t m) { _minutes = m % 60; }
    void setSeconds(uint8_t s) { _seconds = s % 60; }

    void incMinutes() { _minutes = (_minutes + 1) % 60; }
    void decMinutes() { _minutes = (_minutes == 0) ? 59 : _minutes - 1; }
    void incSeconds() { _seconds = (_seconds + 1) % 60; }
    void decSeconds() { _seconds = (_seconds == 0) ? 59 : _seconds - 1; }

  private:
    volatile uint8_t _minutes;
    volatile uint8_t _seconds;
    volatile State _state;
};

// =============================================================================
//  Classe Siren - FSM IDLE/BEEPING, pulsa o buzzer enquanto ativa.
//  Usa analogWrite para gerar amplitude PWM no buzzer passivo/ativo.
// =============================================================================
class Siren {
  public:
    enum State { IDLE, BEEP_ON, BEEP_OFF };

    void begin(uint8_t pin) {
      _pin = pin;
      _state = IDLE;
      _tEdge = 0;
      pinMode(_pin, OUTPUT);
      analogWrite(_pin, 0);
    }

    void trigger() {
      if (_state == IDLE) {
        _state = BEEP_ON;
        _tEdge = millis();
        analogWrite(_pin, 180);
      }
    }

    void stop() {
      _state = IDLE;
      analogWrite(_pin, 0);
    }

    bool isActive() const { return _state != IDLE; }

    // Atualiza a FSM, alternando ON/OFF a cada 300 ms (efeito de sirene)
    void update() {
      if (_state == IDLE) return;
      unsigned long now = millis();
      if (_state == BEEP_ON && now - _tEdge >= 300) {
        analogWrite(_pin, 0);
        _state = BEEP_OFF;
        _tEdge = now;
      } else if (_state == BEEP_OFF && now - _tEdge >= 300) {
        analogWrite(_pin, 180);
        _state = BEEP_ON;
        _tEdge = now;
      }
    }

  private:
    uint8_t _pin;
    State _state;
    unsigned long _tEdge;
};

// =============================================================================
//  Instâncias globais
// =============================================================================
LiquidCrystal lcd(PIN_LCD_RS, PIN_LCD_E, PIN_LCD_D4, PIN_LCD_D5,
                  PIN_LCD_D6, PIN_LCD_D7);
Button   joyButton;
Joystick joystick;
Clock    rtc;
Clock    alarme;
Siren    siren;

// FSM principal
enum MainState {
  SHOW_CLOCK,
  SET_CLOCK_MM,
  SET_CLOCK_SS,
  SET_ALARM_MM,
  SET_ALARM_SS,
  ALARM_RINGING
};
MainState mainState = SHOW_CLOCK;

bool alarmEnabled = false;
bool needRedraw = true;
unsigned long blinkRef = 0;
bool blinkOn = true;

// =============================================================================
//  ISR do Timer1 - tick de 1 segundo para o relógio principal
// =============================================================================
ISR(TIMER1_COMPA_vect) {
  rtc.tick();
  needRedraw = true; // força atualização do display a cada segundo
}

// Configura Timer1 em modo CTC para 1 Hz (compare match a cada 1s).
// f_clk = 16 MHz, prescaler 1024 -> 15625 Hz. OCR1A = 15624 -> 1 Hz.
void setupTimer1Hz() {
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = 0;
  TCNT1  = 0;
  OCR1A  = 15624;
  TCCR1B |= (1 << WGM12);              // modo CTC
  TCCR1B |= (1 << CS12) | (1 << CS10); // prescaler 1024
  TIMSK1 |= (1 << OCIE1A);             // habilita ISR compare match A
  interrupts();
}

// =============================================================================
//  Renderização do LCD - depende do estado atual da FSM principal
// =============================================================================
void printTwoDigits(uint8_t v) {
  if (v < 10) lcd.print('0');
  lcd.print(v);
}

void drawDisplay() {
  uint8_t curMin, curSec;
  rtc.readTime(curMin, curSec);

  // Linha 0: hora atual
  lcd.setCursor(0, 0);
  lcd.print("Hora: ");
  // pisca o campo em edição
  if (mainState == SET_CLOCK_MM && !blinkOn) {
    lcd.print("  ");
  } else {
    printTwoDigits(curMin);
  }
  lcd.print(':');
  if (mainState == SET_CLOCK_SS && !blinkOn) {
    lcd.print("  ");
  } else {
    printTwoDigits(curSec);
  }
  lcd.print("    "); // limpa resto da linha

  // Linha 1: alarme
  lcd.setCursor(0, 1);
  lcd.print("Alrm: ");
  if (mainState == SET_ALARM_MM && !blinkOn) {
    lcd.print("  ");
  } else {
    printTwoDigits(alarme.minutes());
  }
  lcd.print(':');
  if (mainState == SET_ALARM_SS && !blinkOn) {
    lcd.print("  ");
  } else {
    printTwoDigits(alarme.seconds());
  }
  lcd.print("  "); // limpa posições 12-13 antes do indicador

  // indicador de estado (canto direito da linha 1)
  lcd.setCursor(14, 1);
  switch (mainState) {
    case SHOW_CLOCK:    lcd.print(alarmEnabled ? " A" : "  "); break;
    case SET_CLOCK_MM:  lcd.print("Hm"); break;
    case SET_CLOCK_SS:  lcd.print("Hs"); break;
    case SET_ALARM_MM:  lcd.print("Am"); break;
    case SET_ALARM_SS:  lcd.print("As"); break;
    case ALARM_RINGING: lcd.print("!!"); break;
  }
}

// =============================================================================
//  Lógica de transição da FSM principal
// =============================================================================
void handleButtonPressed() {
  // Botão do joystick: avança o estado (ciclo de edição).
  // Se alarme estiver tocando, qualquer pressão silencia.
  if (mainState == ALARM_RINGING) {
    siren.stop();
    mainState = SHOW_CLOCK;
    alarmEnabled = false;
    needRedraw = true;
    return;
  }

  switch (mainState) {
    case SHOW_CLOCK:    mainState = SET_CLOCK_MM; rtc.pause(); break;
    case SET_CLOCK_MM:  mainState = SET_CLOCK_SS; break;
    case SET_CLOCK_SS:  mainState = SET_ALARM_MM; break;
    case SET_ALARM_MM:  mainState = SET_ALARM_SS; break;
    case SET_ALARM_SS:
      mainState = SHOW_CLOCK;
      rtc.resume();
      alarmEnabled = true;
      break;
    default: break;
  }
  needRedraw = true;
}

void handleJoystick(Joystick::Direction dir) {
  if (dir == Joystick::DIR_NONE) return;

  // Qualquer direção positiva (UP ou RIGHT) incrementa o campo em foco;
  // qualquer direção negativa (DOWN ou LEFT) decrementa. Decisão de UX
  // que torna o ajuste tolerante a movimentos imprecisos do joystick.
  switch (mainState) {
    case SET_CLOCK_MM:
      if (dir == Joystick::DIR_UP || dir == Joystick::DIR_RIGHT) rtc.incMinutes();
      else if (dir == Joystick::DIR_DOWN || dir == Joystick::DIR_LEFT) rtc.decMinutes();
      break;
    case SET_CLOCK_SS:
      if (dir == Joystick::DIR_UP || dir == Joystick::DIR_RIGHT) rtc.incSeconds();
      else if (dir == Joystick::DIR_DOWN || dir == Joystick::DIR_LEFT) rtc.decSeconds();
      break;
    case SET_ALARM_MM:
      if (dir == Joystick::DIR_UP || dir == Joystick::DIR_RIGHT) alarme.incMinutes();
      else if (dir == Joystick::DIR_DOWN || dir == Joystick::DIR_LEFT) alarme.decMinutes();
      break;
    case SET_ALARM_SS:
      if (dir == Joystick::DIR_UP || dir == Joystick::DIR_RIGHT) alarme.incSeconds();
      else if (dir == Joystick::DIR_DOWN || dir == Joystick::DIR_LEFT) alarme.decSeconds();
      break;
    default: return;
  }
  needRedraw = true;
}

// Verifica se o horário atual coincide com o alarme.
// Comparação feita uma vez por segundo (quando seconds muda).
void checkAlarm() {
  static uint8_t lastSec = 255;
  uint8_t m, s;
  rtc.readTime(m, s);
  if (s == lastSec) return;
  lastSec = s;

  if (alarmEnabled && mainState == SHOW_CLOCK
      && m == alarme.minutes()
      && s == alarme.seconds()) {
    mainState = ALARM_RINGING;
    siren.trigger();
    needRedraw = true;
  }
}

// =============================================================================
//  setup / loop
// =============================================================================
void setup() {
  pinMode(13, OUTPUT);
  digitalWrite(13, HIGH);

  lcd.begin(16, 2);
  lcd.clear();

  joyButton.begin(PIN_JOY_SW);
  joystick.begin(PIN_JOY_X, PIN_JOY_Y);
  rtc.begin();
  alarme.begin();
  siren.begin(PIN_BUZZER);

  lcd.setCursor(0, 0);
  lcd.print("Lab2 - Alarme");
  lcd.setCursor(0, 1);
  lcd.print("Inicializando...");
  delay(800);
  lcd.clear();

  // Timer1 iniciado por último para que a contagem do relógio comece
  // exatamente quando a tela de operação é exibida pela primeira vez.
  setupTimer1Hz();
}

void loop() {
  // 1) Atualiza entradas (com debouncing via FSM dentro das classes)
  Button::Event   btnEv = joyButton.update();
  Joystick::Direction joyEv = joystick.update();

  // 2) Despacha eventos para a FSM principal
  if (btnEv == Button::EV_PRESSED) handleButtonPressed();
  handleJoystick(joyEv);

  // 3) Lógica de domínio
  checkAlarm();
  siren.update();

  // 4) Pisca dos campos em edição (400 ms = 2,5 Hz)
  unsigned long now = millis();
  if (mainState != SHOW_CLOCK && mainState != ALARM_RINGING) {
    if (now - blinkRef >= 400) {
      blinkRef = now;
      blinkOn = !blinkOn;
      needRedraw = true;
    }
  } else {
    blinkOn = true;
  }

  // 5) Redesenha apenas quando necessário (evita flicker)
  if (needRedraw) {
    drawDisplay();
    needRedraw = false;
  }
}
