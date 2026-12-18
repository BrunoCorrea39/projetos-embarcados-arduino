/*
 * ============================================================================
 * Laboratório 3 - Alarme com Arduino utilizando FreeRTOS 
 * Versão Final Consolidada: Filtro de Comandos Repetidos nas Melodias
 * ============================================================================
 */

#include <Arduino_FreeRTOS.h>
#include <queue.h>
#include <semphr.h>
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

// --------- Constantes de Hardware ---------
static const TickType_t DEBOUNCE_TICKS = 30 / portTICK_PERIOD_MS;
static const TickType_t JOY_DEBOUNCE_TICKS = 120 / portTICK_PERIOD_MS;
static const TickType_t JOY_REPEAT_TICKS = 250 / portTICK_PERIOD_MS;

static const int JOY_THRESHOLD_HIGH = 800;
static const int JOY_THRESHOLD_LOW  = 223;
static const int JOY_CENTER_HIGH = 600;
static const int JOY_CENTER_LOW  = 423;

// =============================================================================
//  BANCO DE DADOS DE MELODIAS (Easter Eggs)
// =============================================================================
#define NUM_MELODIES 4

// 0: Sirene Padrão (Feita via PWM direto na Task)

// 1: Super Mario Intro (ESQUERDA)
const int mel1_notes[] = { 659, 659, 0, 659, 0, 523, 659, 0, 784, 0, 392, 0 };
const int mel1_durs[]  = { 150, 150, 150, 150, 150, 150, 150, 150, 300, 300, 300, 300 };
const int mel1_len     = 12;

// 2: Star Wars / Marcha Imperial (DIREITA)
const int mel2_notes[] = { 440, 440, 440, 349, 523, 440, 349, 523, 440, 0 };
const int mel2_durs[]  = { 500, 500, 500, 350, 150, 500, 350, 150, 650, 500 };
const int mel2_len     = 10;

// 3: Megalovania (CIMA)
const int mel3_notes[] = { 294, 294, 587, 440, 0, 415, 392, 349, 294, 349, 392, 0 };
const int mel3_durs[]  = { 125, 125, 250, 250, 125, 250, 250, 250, 125, 125, 125, 400 };
const int mel3_len     = 12;

const int* melodies[NUM_MELODIES] = { NULL, mel1_notes, mel2_notes, mel3_notes };
const int* durations[NUM_MELODIES] = { NULL, mel1_durs, mel2_durs, mel3_durs };
const int  lengths[NUM_MELODIES]  = { 0, mel1_len, mel2_len, mel3_len };

volatile int currentMelody = 0;
volatile bool changeMelody = false;

// =============================================================================
//  Classes de Hardware Adaptadas para RTOS
// =============================================================================
class Button {
  public:
    enum Event { EV_NONE, EV_SHORT_PRESS, EV_LONG_PRESS };
    void begin(uint8_t pin) {
      _pin = pin;
      pinMode(_pin, INPUT_PULLUP);
      _state = ST_RELEASED;
      _lastChange = 0;
    }
    Event update() {
      int reading = digitalRead(_pin);
      TickType_t now = xTaskGetTickCount(); 
      Event ev = EV_NONE;
      
      switch (_state) {
        case ST_RELEASED:
          if (reading == LOW) { _lastChange = now; _state = ST_DEBOUNCE_PRESS; }
          break;
        case ST_DEBOUNCE_PRESS:
          if (reading == HIGH) _state = ST_RELEASED;
          else if (now - _lastChange >= DEBOUNCE_TICKS) { 
            _state = ST_PRESSED; 
            _pressTime = now; 
          }
          break;
        case ST_PRESSED:
          if (reading == HIGH) { 
            _lastChange = now; 
            _state = ST_DEBOUNCE_RELEASE; 
            ev = EV_SHORT_PRESS; 
          } 
          else if (now - _pressTime >= (3000 / portTICK_PERIOD_MS)) {
            _state = ST_LONG_PRESSED;
            ev = EV_LONG_PRESS; 
          }
          break;
        case ST_LONG_PRESSED:
          if (reading == HIGH) { _lastChange = now; _state = ST_DEBOUNCE_RELEASE; }
          break;
        case ST_DEBOUNCE_RELEASE:
          if (reading == LOW) {
            _lastChange = now; 
          } else if (now - _lastChange >= DEBOUNCE_TICKS) { 
            _state = ST_RELEASED; 
          }
          break;
      }
      return ev;
    }
  private:
    enum State { ST_RELEASED, ST_DEBOUNCE_PRESS, ST_PRESSED, ST_LONG_PRESSED, ST_DEBOUNCE_RELEASE };
    uint8_t _pin; State _state; TickType_t _lastChange; TickType_t _pressTime;
};

class Joystick {
  public:
    enum Direction { DIR_NONE, DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT };
    void begin(uint8_t pinX, uint8_t pinY) {
      _pinX = pinX; _pinY = pinY;
      _stateX = AX_CENTER; _stateY = AX_CENTER;
      _tEdgeX = 0; _tEdgeY = 0; _tRepeatX = 0; _tRepeatY = 0;
    }
    Direction update() {
      int x = analogRead(_pinX);
      int y = analogRead(_pinY);
      TickType_t now = xTaskGetTickCount();
      Direction evY = updateAxis(y, _stateY, _tEdgeY, _tRepeatY, now, DIR_UP, DIR_DOWN);
      Direction evX = updateAxis(x, _stateX, _tEdgeX, _tRepeatX, now, DIR_LEFT, DIR_RIGHT);
      return (evY != DIR_NONE) ? evY : evX;
    }
  private:
    enum AxisState { AX_CENTER, AX_DEBOUNCE_HIGH, AX_DEBOUNCE_LOW, AX_HIGH, AX_LOW };
    uint8_t _pinX, _pinY;
    AxisState _stateX, _stateY;
    TickType_t _tEdgeX, _tEdgeY, _tRepeatX, _tRepeatY;

    Direction updateAxis(int v, AxisState& st, TickType_t& tEdge,
                         TickType_t& tRepeat, TickType_t now,
                         Direction dirHigh, Direction dirLow) {
      Direction ev = DIR_NONE;
      switch (st) {
        case AX_CENTER:
          if (v > JOY_THRESHOLD_HIGH) { st = AX_DEBOUNCE_HIGH; tEdge = now; }
          else if (v < JOY_THRESHOLD_LOW) { st = AX_DEBOUNCE_LOW; tEdge = now; }
          break;
        case AX_DEBOUNCE_HIGH:
          if (v <= JOY_THRESHOLD_HIGH) st = AX_CENTER;
          else if (now - tEdge >= JOY_DEBOUNCE_TICKS) { st = AX_HIGH; tRepeat = now; ev = dirHigh; }
          break;
        case AX_DEBOUNCE_LOW:
          if (v >= JOY_THRESHOLD_LOW) st = AX_CENTER;
          else if (now - tEdge >= JOY_DEBOUNCE_TICKS) { st = AX_LOW; tRepeat = now; ev = dirLow; }
          break;
        case AX_HIGH:
          if (v < JOY_CENTER_HIGH) st = AX_CENTER;
          else if (now - tRepeat >= JOY_REPEAT_TICKS) { tRepeat = now; ev = dirHigh; }
          break;
        case AX_LOW:
          if (v > JOY_CENTER_LOW) st = AX_CENTER;
          else if (now - tRepeat >= JOY_REPEAT_TICKS) { tRepeat = now; ev = dirLow; }
          break;
      }
      return ev;
    }
};

class Clock {
  public:
    enum State { RUN, PAUSED };
    void begin(uint8_t h = 0, uint8_t m = 0, uint8_t s = 0) { 
      _hours = h % 24;
      _minutes = m % 60; 
      _seconds = s % 60; 
      _state = RUN; 
    }
    void tick() {
      if (_state != RUN) return;
      _seconds++;
      if (_seconds >= 60) { 
        _seconds = 0; 
        _minutes++; 
        if (_minutes >= 60) { 
          _minutes = 0; 
          _hours++;
          if (_hours >= 24) _hours = 0;
        } 
      }
    }
    void pause()  { _state = PAUSED; }
    void resume() { _state = RUN; }
    
    uint8_t hours() const { return _hours; }
    uint8_t minutes() const { return _minutes; }
    uint8_t seconds() const { return _seconds; }
    
    void readTime(uint8_t& h, uint8_t& m, uint8_t& s) const { h = _hours; m = _minutes; s = _seconds; }
    
    void setTime(uint8_t h, uint8_t m, uint8_t s) {
        _hours = h % 24;
        _minutes = m % 60;
        _seconds = s % 60;
    }
    
    void incHours()   { _hours = (_hours + 1) % 24; }
    void decHours()   { _hours = (_hours == 0) ? 23 : _hours - 1; }
    void incMinutes() { _minutes = (_minutes + 1) % 60; }
    void decMinutes() { _minutes = (_minutes == 0) ? 59 : _minutes - 1; }
    void incSeconds() { _seconds = (_seconds + 1) % 60; }
    void decSeconds() { _seconds = (_seconds == 0) ? 59 : _seconds - 1; }
    
  private:
    uint8_t _hours;
    uint8_t _minutes;
    uint8_t _seconds;
    State _state;
};

// =============================================================================
//  Recursos do RTOS e Variáveis Globais
// =============================================================================
LiquidCrystal lcd(PIN_LCD_RS, PIN_LCD_E, PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7);
Button   joyButton;
Joystick joystick;
Clock    rtc;
Clock    alarme;

enum InputEvent { EV_BTN_SHORT_PRESS, EV_BTN_LONG_PRESS, EV_JOY_UP, EV_JOY_DOWN, EV_JOY_LEFT, EV_JOY_RIGHT, EV_ALARM_MATCH };
enum MainState { SHOW_CLOCK, SET_CLOCK_HH, SET_CLOCK_MM, SET_CLOCK_SS, SET_ALARM_HH, SET_ALARM_MM, SET_ALARM_SS, ALARM_RINGING };

volatile MainState mainState = SHOW_CLOCK;
volatile bool alarmEnabled = false;
volatile bool blinkOn = true;

QueueHandle_t eventQueue;
SemaphoreHandle_t alarmSemaphore;

void TaskInput(void *pvParameters);
void TaskUI(void *pvParameters);
void TaskClock(void *pvParameters);
void TaskSiren(void *pvParameters);

// =============================================================================
//  Setup
// =============================================================================
void setup() {
  lcd.begin(16, 2);
  joyButton.begin(PIN_JOY_SW);
  joystick.begin(PIN_JOY_X, PIN_JOY_Y);
  
  rtc.begin(14, 40, 0); 
  alarme.begin(14, 40, 10);
  alarmEnabled = true; 
  
  pinMode(PIN_BUZZER, OUTPUT);
  noTone(PIN_BUZZER); 
  analogWrite(PIN_BUZZER, 0); 

  eventQueue = xQueueCreate(10, sizeof(InputEvent));
  alarmSemaphore = xSemaphoreCreateBinary();

  xTaskCreate(TaskInput,     "Input", 150, NULL, 1, NULL);
  xTaskCreate(TaskUI,        "UI",    300, NULL, 2, NULL); 
  xTaskCreate(TaskClock,     "Clock", 150, NULL, 3, NULL);
  xTaskCreate(TaskSiren,     "Siren", 150, NULL, 1, NULL);
}

void loop() {}

// =============================================================================
//  TASKS
// =============================================================================

void TaskInput(void *pvParameters) {
  (void) pvParameters;
  for (;;) {
    Button::Event btnEv = joyButton.update();
    
    if (btnEv == Button::EV_SHORT_PRESS) {
      InputEvent ev = EV_BTN_SHORT_PRESS;
      xQueueSend(eventQueue, &ev, 0);
    } else if (btnEv == Button::EV_LONG_PRESS) {
      InputEvent ev = EV_BTN_LONG_PRESS;
      xQueueSend(eventQueue, &ev, 0);
    }

    Joystick::Direction dir = joystick.update();
    if (dir != Joystick::DIR_NONE) {
      InputEvent ev;
      if (dir == Joystick::DIR_UP)         ev = EV_JOY_UP;
      else if (dir == Joystick::DIR_DOWN)  ev = EV_JOY_DOWN;
      else if (dir == Joystick::DIR_LEFT)  ev = EV_JOY_LEFT;
      else if (dir == Joystick::DIR_RIGHT) ev = EV_JOY_RIGHT;
      xQueueSend(eventQueue, &ev, 0);
    }
    vTaskDelay( 30 / portTICK_PERIOD_MS );
  }
}

void TaskClock(void *pvParameters) {
  (void) pvParameters;
  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t xFrequency = (1000 / portTICK_PERIOD_MS); 

  for (;;) {
    vTaskDelayUntil(&xLastWakeTime, xFrequency);
    rtc.tick();

    uint8_t h, m, s;
    rtc.readTime(h, m, s);
    if (alarmEnabled && mainState == SHOW_CLOCK && h == alarme.hours() && m == alarme.minutes() && s == alarme.seconds()) {
      InputEvent ev = EV_ALARM_MATCH;
      xQueueSend(eventQueue, &ev, 0);
    }
  }
}

void TaskSiren(void *pvParameters) {
  (void) pvParameters;

  for (;;) {
    if (xSemaphoreTake(alarmSemaphore, portMAX_DELAY) == pdTRUE) {
      int currentNote = 0;
      changeMelody = false;
      
      while (mainState == ALARM_RINGING) {
        if (changeMelody) {
          currentNote = 0; 
          changeMelody = false;
          noTone(PIN_BUZZER);         
          analogWrite(PIN_BUZZER, 0); 
        }

        if (currentMelody == 0) {
          analogWrite(PIN_BUZZER, 180); 
          TickType_t ticksToWait = 300 / portTICK_PERIOD_MS;
          TickType_t elapsed = 0;
          while (elapsed < ticksToWait && mainState == ALARM_RINGING && !changeMelody) {
            vTaskDelay(20 / portTICK_PERIOD_MS);
            elapsed += 20 / portTICK_PERIOD_MS;
          }
          analogWrite(PIN_BUZZER, 0); 
          if (changeMelody || mainState != ALARM_RINGING) continue;
          elapsed = 0;
          while (elapsed < ticksToWait && mainState == ALARM_RINGING && !changeMelody) {
            vTaskDelay(20 / portTICK_PERIOD_MS);
            elapsed += 20 / portTICK_PERIOD_MS;
          }
        } 
        else {
          int freq = melodies[currentMelody][currentNote];
          int duration = durations[currentMelody][currentNote];

          if (freq > 0) {
            tone(PIN_BUZZER, freq);
          } else {
            noTone(PIN_BUZZER);
          }

          TickType_t ticksToWait = (duration * 1.30) / portTICK_PERIOD_MS;
          if (ticksToWait == 0) ticksToWait = 1;
          TickType_t elapsed = 0;
          
          while (elapsed < ticksToWait && mainState == ALARM_RINGING && !changeMelody) {
            TickType_t chunk = 20 / portTICK_PERIOD_MS;
            if (chunk == 0) chunk = 1;
            if (elapsed + chunk > ticksToWait) chunk = ticksToWait - elapsed;
            vTaskDelay(chunk);
            elapsed += chunk;
          }
          
          noTone(PIN_BUZZER);

          if (changeMelody || mainState != ALARM_RINGING) {
            continue;
          }

          currentNote++;
          if (currentNote >= lengths[currentMelody]) {
            currentNote = 0;
            TickType_t pauseTicks = 500 / portTICK_PERIOD_MS;
            elapsed = 0;
            while (elapsed < pauseTicks && mainState == ALARM_RINGING && !changeMelody) {
              TickType_t chunk = 20 / portTICK_PERIOD_MS;
              if (chunk == 0) chunk = 1;
              vTaskDelay(chunk);
              elapsed += chunk;
            }
          }
        }
      }
      noTone(PIN_BUZZER);
      analogWrite(PIN_BUZZER, 0);
    }
  }
}

void printTwoDigits(uint8_t v) {
  if (v < 10) lcd.print('0');
  lcd.print(v);
}

void TaskUI(void *pvParameters) {
  (void) pvParameters;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Lab 3 - RTOS");
  vTaskDelay(1500 / portTICK_PERIOD_MS);
  lcd.clear();

  bool needRedraw = true; 

  for (;;) {
    InputEvent ev;
    
    if (xQueueReceive(eventQueue, &ev, (400 / portTICK_PERIOD_MS)) == pdPASS) {
      needRedraw = true;

      if (mainState == ALARM_RINGING) {
        
        if (ev == EV_JOY_DOWN) {
          uint8_t curHour, curMin, curSec;
          rtc.readTime(curHour, curMin, curSec); 
          curSec += 10; 
          if (curSec >= 60) {
            curSec -= 60;
            curMin++;
            if (curMin >= 60) { curMin = 0; curHour++; if (curHour >= 24) curHour = 0; }
          }
          alarme.setTime(curHour, curMin, curSec); 
          mainState = SHOW_CLOCK; 
        
        // =====================================================================
        //  CONDIÇÕES DE GUARDA IMPLEMENTADAS CONTRA REINICIALIZAÇÃO REPETIDA
        // =====================================================================
        } else if (ev == EV_JOY_LEFT) {
          // ATALHO: SUPER MARIO (Só reinicia se não for ela mesma que está tocando)
          if (currentMelody != 1) {
            currentMelody = 1;
            changeMelody = true; 
          }
          
        } else if (ev == EV_JOY_RIGHT) {
          // ATALHO: STAR WARS (Só reinicia se não for ela mesma que está tocando)
          if (currentMelody != 2) {
            currentMelody = 2;
            changeMelody = true; 
          }
          
        } else if (ev == EV_JOY_UP) {
          // ATALHO: MEGALOVANIA (Só reinicia se não for ela mesma que está tocando)
          if (currentMelody != 3) {
            currentMelody = 3;
            changeMelody = true; 
          }
          
        } else if (ev == EV_BTN_SHORT_PRESS) {
          alarmEnabled = false;
          mainState = SHOW_CLOCK;
        }
      } 
      else if (ev == EV_ALARM_MATCH) {
        mainState = ALARM_RINGING;
        currentMelody = 0; 
        changeMelody = true; 
        xSemaphoreGive(alarmSemaphore); 
      }
      
      // Lógica de Seleção e Salvamento (Botões)
      else if (ev == EV_BTN_SHORT_PRESS || ev == EV_BTN_LONG_PRESS) {
        switch (mainState) {
          case SHOW_CLOCK:   
            if (ev == EV_BTN_LONG_PRESS) {
              mainState = SET_CLOCK_HH; 
              rtc.pause(); 
            } else {
              mainState = SET_ALARM_HH; 
            }
            break;
            
          case SET_CLOCK_HH:
          case SET_CLOCK_MM:
          case SET_CLOCK_SS:
            mainState = SHOW_CLOCK;
            rtc.resume();
            break; 
          
          case SET_ALARM_HH:
          case SET_ALARM_MM:
          case SET_ALARM_SS:
            mainState = SHOW_CLOCK;
            alarmEnabled = true;
            break;
          
          default: break;
        }
      } 
      
      // Lógica de Navegação e Ajuste (Joystick)
      else { 
        switch (mainState) {
          case SET_CLOCK_HH:
            if (ev == EV_JOY_UP)         rtc.incHours();
            else if (ev == EV_JOY_DOWN)  rtc.decHours();
            else if (ev == EV_JOY_RIGHT) mainState = SET_CLOCK_MM; 
            break;
          case SET_CLOCK_MM:
            if (ev == EV_JOY_UP)         rtc.incMinutes();
            else if (ev == EV_JOY_DOWN)  rtc.decMinutes();
            else if (ev == EV_JOY_LEFT)  mainState = SET_CLOCK_HH; 
            else if (ev == EV_JOY_RIGHT) mainState = SET_CLOCK_SS; 
            break;
          case SET_CLOCK_SS:
            if (ev == EV_JOY_UP)         rtc.incSeconds();
            else if (ev == EV_JOY_DOWN)  rtc.decSeconds();
            else if (ev == EV_JOY_LEFT)  mainState = SET_CLOCK_MM; 
            break;

          case SET_ALARM_HH:
            if (ev == EV_JOY_UP)         alarme.incHours();
            else if (ev == EV_JOY_DOWN)  alarme.decHours();
            else if (ev == EV_JOY_RIGHT) mainState = SET_ALARM_MM; 
            break;
          case SET_ALARM_MM:
            if (ev == EV_JOY_UP)         alarme.incMinutes();
            else if (ev == EV_JOY_DOWN)  alarme.decMinutes();
            else if (ev == EV_JOY_LEFT)  mainState = SET_ALARM_HH; 
            else if (ev == EV_JOY_RIGHT) mainState = SET_ALARM_SS; 
            break;
          case SET_ALARM_SS:
            if (ev == EV_JOY_UP)         alarme.incSeconds();
            else if (ev == EV_JOY_DOWN)  alarme.decSeconds();
            else if (ev == EV_JOY_LEFT)  mainState = SET_ALARM_MM; 
            break;
            
          default: break;
        }
      }
      blinkOn = true; 
    } else {
      if (mainState != SHOW_CLOCK && mainState != ALARM_RINGING) {
        blinkOn = !blinkOn;
        needRedraw = true;
      } else {
        needRedraw = true; 
      }
    }

    if (needRedraw) {
      uint8_t curHour, curMin, curSec;
      rtc.readTime(curHour, curMin, curSec);

      lcd.setCursor(0, 0);
      lcd.print("Hora: ");
      if (mainState == SET_CLOCK_HH && !blinkOn) lcd.print("  ");
      else printTwoDigits(curHour);
      lcd.print(':');
      if (mainState == SET_CLOCK_MM && !blinkOn) lcd.print("  ");
      else printTwoDigits(curMin);
      lcd.print(':');
      if (mainState == SET_CLOCK_SS && !blinkOn) lcd.print("  ");
      else printTwoDigits(curSec);
      lcd.print("  "); 

      lcd.setCursor(0, 1);
      lcd.print("Alrm: ");
      if (mainState == SET_ALARM_HH && !blinkOn) lcd.print("  ");
      else printTwoDigits(alarme.hours());
      lcd.print(':');
      if (mainState == SET_ALARM_MM && !blinkOn) lcd.print("  ");
      else printTwoDigits(alarme.minutes());
      lcd.print(':');
      if (mainState == SET_ALARM_SS && !blinkOn) lcd.print("  ");
      else printTwoDigits(alarme.seconds());
      lcd.print("  "); 

      lcd.setCursor(14, 1);
      switch (mainState) {
        case SHOW_CLOCK:    lcd.print(alarmEnabled ? " A" : "  "); break;
        case SET_CLOCK_HH:  lcd.print("Hh"); break;
        case SET_CLOCK_MM:  lcd.print("Hm"); break;
        case SET_CLOCK_SS:  lcd.print("Hs"); break;
        case SET_ALARM_HH:  lcd.print("Ah"); break;
        case SET_ALARM_MM:  lcd.print("Am"); break;
        case SET_ALARM_SS:  lcd.print("As"); break;
        case ALARM_RINGING: lcd.print("!!"); break; 
      }
      needRedraw = false;
    }
  }
}