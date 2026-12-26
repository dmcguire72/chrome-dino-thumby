#include <Thumby.h>
#include <SPI.h>
#include <EEPROM.h>
#include "game.h"
#include "sprites.h"

constexpr uint32_t STEP_US = 33333;
constexpr uint32_t RESTART_DELAY_MS = 1200;
constexpr uint32_t SAVE_MAGIC = 0x44494E4F;

Thumby thumby = Thumby();
dino::Game game;

struct Save { uint32_t magic; float highest; };

uint32_t nextStep, crashTime, soundEnd;
bool soundPlaying = false;
int flashSteps = 0, flashScore = 0;
bool jumpWas = false, duckWas = false;

void playTone(uint32_t freq, uint32_t durationMs) {
  thumby.play(freq);
  soundEnd = millis() + durationMs;
  soundPlaying = true;
}

void pixel(int x, int y, bool on = true) {
  if (x >= 0 && x < 72 && y >= 0 && y < 40) thumby.drawPixel(x, y, on);
}

void draw(const Sprite& s, int x, int y) {
  for (int i = 0; i < s.w; i++)
    for (int j = 0; j < s.h; j++)
      if (s.data[(j / 8) * s.w + i] & (1 << (j % 8))) pixel(x + i, y + j);
}

void text(const char* str, int x, int y) {
  static const char* CHARS = "0123456789AEGHIMOPRSTVY:";
  static const uint16_t GLYPHS[] = {
    075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717,
    025755, 074747, 034553, 055755, 072227, 057755, 025552, 065644, 065655, 034216,
    072222, 055552, 055222, 002020};
  for (; *str; str++, x += 4) {
    const char* p = strchr(CHARS, *str);
    if (!p) continue;
    uint16_t g = GLYPHS[p - CHARS];
    for (int row = 0; row < 5; row++)
      for (int col = 0; col < 3; col++)
        if (g & (1 << ((4 - row) * 3 + 2 - col))) pixel(x + col, y + row);
  }
}

int feet(float gameBottom) { return (int)gameBottom / 4 + 2; }

struct Cloud { float x; int y, gap; } clouds[6];
int cloudCount = 0;

void updateScenery(bool moving) {
  static int pebbleX[9], pebbleY[9], scroll = 0;
  static bool placed = false;
  if (!placed) {
    for (int i = 0; i < 9; i++) { pebbleX[i] = game.randInt(0, 287); pebbleY[i] = game.randInt(38, 39); }
    placed = true;
  }
  if (moving) scroll = (scroll + (int)game.speed) % 288;
  for (int i = 0; i < 9; i++) pixel(((pebbleX[i] - scroll + 288) % 288) / 4, pebbleY[i]);

  int kept = 0;
  for (int i = 0; i < cloudCount; i++) {
    if (moving) clouds[i].x -= 1;
    if (clouds[i].x + 46 >= 0) clouds[kept++] = clouds[i];
  }
  cloudCount = kept;
  if (cloudCount < 6 && (cloudCount == 0 ||
      (dino::GAME_WIDTH - clouds[cloudCount - 1].x > clouds[cloudCount - 1].gap && game.randInt(0, 1)))) {
    clouds[cloudCount++] = {(float)dino::GAME_WIDTH, game.randInt(30, 71) / 4, game.randInt(100, 400)};
  }
  for (int i = 0; i < cloudCount; i++) draw(CLOUD, (int)clouds[i].x / 4, clouds[i].y);
}

void render() {
  thumby.clear();
  bool moving = game.state == dino::Game::PLAYING;

  if (game.night) {
    static const uint8_t MOON[] = {0x1C, 0x22, 0x41};
    draw(Sprite{3, 7, MOON}, 56 - (game.steps / 16) % 60, 8);
    pixel(20, 9); pixel(44, 15);
  }
  updateScenery(moving);
  thumby.drawLine(0, 36, 71, 36, 1);

  for (int i = 0; i < game.count; i++) {
    const dino::Obstacle& o = game.obstacles[i];
    const dino::TypeDef& t = dino::TYPES[o.kind];
    int x = (int)floorf(o.x / 4), bottom = feet(o.y + t.height);
    if (o.kind == dino::PTERODACTYL) {
      const Sprite& s = (game.steps / 10) % 2 ? BIRD1 : BIRD2;
      draw(s, x, bottom - s.h);
    } else {
      const Sprite& s = o.kind == dino::CACTUS_SMALL ? SMALL : LARGE;
      for (int k = 0; k < o.size; k++) draw(s, x + k * s.w, bottom - s.h);
    }
  }

  const Sprite* d;
  if (game.ducking) d = (game.steps / 8) % 2 ? &DUCK1 : &DUCK2;
  else if (!moving || game.jumping) d = &STAND;
  else d = (game.steps / 5) % 2 ? &RUN1 : &RUN2;
  int top = feet(game.y + dino::TREX_HEIGHT) - d->h;
  draw(*d, dino::TREX_X / 4, top);
  if (game.state == dino::Game::WAITING && millis() % 4000 < 150) pixel(3 + 7, top + 1);

  char buf[12];
  if (game.highest > 0) {
    snprintf(buf, sizeof(buf), "HI%05d", dino::Game::score(game.highest));
    text(buf, 0, 0);
  }

  if (flashSteps == 0 || (flashSteps / 8) % 2 == 0) {
    snprintf(buf, sizeof(buf), "%05d", flashSteps ? flashScore : dino::Game::score(game.distance));
    text(buf, 53, 0);
  }

  if (game.state == dino::Game::WAITING) text("PRESS A", 22, 14);
  if (game.state == dino::Game::GAME_OVER) {
    text("GAME OVER", 18, 10);
    if (millis() - crashTime >= RESTART_DELAY_MS) text("A:RETRY", 22, 18);
  }

  uint8_t* fb = thumby.getBuffer();
  if (game.night)
    for (int i = 0; i < thumby.getBufferSize(); i++) fb[i] ^= 0xFF;
  thumby.writeBuffer(fb, thumby.getBufferSize());
}

void saveHighScore() {
  EEPROM.put(0, Save{SAVE_MAGIC, game.highest});
  EEPROM.commit();
}

void setup() {
  SPI.setRX(NOPIN);
  thumby.begin();

  EEPROM.begin(256);
  Save s;
  EEPROM.get(0, s);
  if (s.magic == SAVE_MAGIC) game.highest = s.highest;
  nextStep = micros();
}

void loop() {
  if ((int32_t)(micros() - nextStep) < 0) return;
  nextStep += STEP_US;
  if ((int32_t)(micros() - nextStep) > (int32_t)STEP_US) nextStep = micros();

  if (soundPlaying && (int32_t)(millis() - soundEnd) >= 0) {
    thumby.stopPlay();
    soundPlaying = false;
  }

  bool jump = thumby.isPressed(BUTTON_A | BUTTON_B | BUTTON_U);
  bool duck = thumby.isPressed(BUTTON_D);
  dino::Input in = {jump && !jumpWas, !jump && jumpWas, duck && !duckWas, !duck && duckWas};
  jumpWas = jump;
  duckWas = duck;

  if (game.state == dino::Game::WAITING) game.rng ^= micros() | 1;

  uint8_t sounds;
  bool ready = millis() - crashTime >= RESTART_DELAY_MS;
  if (game.state == dino::Game::GAME_OVER && ready && in.jumpPressed) {
    game.sounds = 0;
    game.restart();
    flashSteps = 0;
    sounds = game.sounds;
  } else {
    game.step(in);
    sounds = game.sounds;
  }

  if (game.state == dino::Game::GAME_OVER && game.highest > 0 &&
      thumby.isPressed(BUTTON_L) && thumby.isPressed(BUTTON_R)) {
    game.highest = 0;
    saveHighScore();
  }

  if (flashSteps) flashSteps--;
  if (sounds & dino::SND_PRESS) playTone(2000, 40);
  if (sounds & dino::SND_SCORE) {
    playTone(3200, 120);
    flashSteps = 47;
    flashScore = dino::Game::score(game.distance) / 100 * 100;
  }
  if (sounds & dino::SND_HIT) {
    playTone(1000, 200);
    crashTime = millis();
    flashSteps = 0;
    if (game.newHigh) saveHighScore();
  }
  render();
}