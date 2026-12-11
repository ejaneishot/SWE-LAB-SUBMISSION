#include <EEPROM.h>

const uint8_t  BTN[3]  = {2, 3, 4};
const uint8_t  LED[3]  = {8, 9, 10};
const uint8_t  BUZ     = 6;
const uint16_t FREQ[3] = {262, 330, 392};

const uint8_t  MAX_LEVEL = 10, START_LEN = 3;
const uint8_t  MAX_LEN   = MAX_LEVEL + START_LEN - 1;   // 12
const uint8_t  DEBOUNCE_MS = 30, GAP_MS = 100;
const uint16_t ERR_MS = 900, PRE_PLAY_MS = 600, ERR_FREQ = 120;
const uint8_t  EE_ADDR = 0, EE_MAGIC = 0xA5;
const int8_t   NONE = -1, MULTI = 3;

enum GameState { NEW_GAME, PLAYBACK, INPUT_PHASE, ERROR_PHASE };
GameState state = NEW_GAME;

uint8_t seq[MAX_LEN], seqLen, level, inputIdx, playIdx, highScore;
bool noteOn, needRelease;
unsigned long tMark, tChange;
uint16_t waitMs;
uint8_t rawMask, stableMask;
int8_t pressEvent = NONE;

void setup() {
  for (uint8_t i = 0; i < 3; i++) { pinMode(BTN[i], INPUT_PULLUP); pinMode(LED[i], OUTPUT); }
  pinMode(BUZ, OUTPUT);
  Serial.begin(9600);
  randomSeed(analogRead(A0));
  loadHighScore();
}

void loop() {
  unsigned long now = millis();
  readUserInput(now);                       // always debounce and events used only in INPUT_PHASE
  switch (state) {
    case NEW_GAME:    level = 1; generateSequence(); startLevel(now); break;
    case PLAYBACK:    playSequence(now); break;   // input ignored here
    case INPUT_PHASE: evaluate(now);     break;
    case ERROR_PHASE: runError(now);     break;
  }
}

// sequence
void generateSequence() {
  seqLen = START_LEN;
  for (uint8_t i = 0; i < seqLen; i++) seq[i] = random(3);
}

void startLevel(unsigned long now) {
  updateHighScore(level);                   // level reached (covers the level a failure occurs in)
  allLeds(LOW); noTone(BUZ);
  playIdx = 0; noteOn = false;
  tMark = now; waitMs = PRE_PLAY_MS;
  state = PLAYBACK;
  Serial.print(F("Level ")); Serial.println(level);
}

uint16_t noteDuration() {
  int d = 400 - 20 * (level - 1);
  return d < 200 ? 200 : d;                 // max(200, 400 - 20*(level-1))
}

void playSequence(unsigned long now) {
  if (now - tMark < waitMs) return;
  tMark = now;
  if (noteOn) {                             // note finished -> 100 ms gap
    allLeds(LOW); noteOn = false; waitMs = GAP_MS; playIdx++;
  } else if (playIdx < seqLen) {            // start next note
    waitMs = noteDuration();
    digitalWrite(LED[seq[playIdx]], HIGH);
    tone(BUZ, FREQ[seq[playIdx]], waitMs);
    noteOn = true;
  } else {                                  // playback done -> input
    inputIdx = 0;
    needRelease = (stableMask != 0);        // a button held from playback must be released first
    state = INPUT_PHASE;
  }
}

// input
void readUserInput(unsigned long now) {
  pressEvent = NONE;
  uint8_t m = 0;
  for (uint8_t i = 0; i < 3; i++) if (digitalRead(BTN[i]) == LOW) m |= 1 << i;
  if (m != rawMask) { rawMask = m; tChange = now; }
  if (now - tChange < DEBOUNCE_MS || m == stableMask) return;   // 30 ms debounce
  stableMask = m;
  if (m == 0)            { needRelease = false; return; }       // released
  if (m & (m - 1))       { pressEvent = MULTI;  return; }       // >1 button = error
  if (!needRelease)      { needRelease = true; pressEvent = m >> 1; }  // 1,2,4 -> 0,1,2
}

void evaluate(unsigned long now) {
  for (uint8_t i = 0; i < 3; i++) digitalWrite(LED[i], (stableMask >> i) & 1);  // feedback
  if (stableMask == 0) noTone(BUZ);
  if (pressEvent == NONE) return;

  if (pressEvent == MULTI || pressEvent != seq[inputIdx]) { startError(now); return; }
  tone(BUZ, FREQ[pressEvent]);
  if (++inputIdx < seqLen) return;

  if (level == MAX_LEVEL) {                 // Level 10 complete: save and restart
    updateHighScore(MAX_LEVEL);
    Serial.println(F("All levels complete!"));
    state = NEW_GAME;
    return;
  }
  level++;
  if (seqLen < MAX_LEN) seq[seqLen++] = random(3);   // append one note, bounds-checked
  startLevel(now);
}

// error
void startError(unsigned long now) {
  updateHighScore(level);
  tone(BUZ, ERR_FREQ, ERR_MS);
  tMark = now; state = ERROR_PHASE;
  Serial.println(F("Wrong! Restarting"));
}

void runError(unsigned long now) {
  unsigned long e = now - tMark;
  if (e >= ERR_MS) { allLeds(LOW); state = NEW_GAME; return; }
  allLeds((e / 150) % 2 == 0);              // flash all LEDs for 900 ms
}

void allLeds(bool on) { for (uint8_t i = 0; i < 3; i++) digitalWrite(LED[i], on); }

// EEPROM
void writeRecord() {
  EEPROM.update(EE_ADDR, EE_MAGIC);
  EEPROM.update(EE_ADDR + 1, highScore);
  EEPROM.update(EE_ADDR + 2, (uint8_t)~highScore);   // checksum
}

void loadHighScore() {
  uint8_t m = EEPROM.read(EE_ADDR), v = EEPROM.read(EE_ADDR + 1), c = EEPROM.read(EE_ADDR + 2);
  if (m == EE_MAGIC && v <= MAX_LEVEL && c == (uint8_t)~v) highScore = v;
  else { highScore = 0; writeRecord(); }   // invalid/blank record -> reset
  Serial.print(F("High score: ")); Serial.println(highScore);
}

void updateHighScore(uint8_t lvl) {
  if (lvl <= highScore) return;            // write only if it exceeds stored max
  highScore = lvl;
  writeRecord();
  Serial.print(F("New high score: ")); Serial.println(highScore);
}