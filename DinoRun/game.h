#pragma once
#include <math.h>
#include <stdint.h>

namespace dino {

constexpr int   GAME_WIDTH = 288;
constexpr float INITIAL_SPEED = 6.0f, MAX_SPEED = 13.0f, ACCELERATION = 0.001f;
constexpr float GAP_COEFFICIENT = 0.6f, MAX_GAP_COEFFICIENT = 1.5f;
constexpr int   TREX_WIDTH = 44, TREX_HEIGHT = 47, TREX_WIDTH_DUCK = 59;
constexpr int   TREX_X = 12;
constexpr float GRAVITY = 0.6f, JUMP_VEL = -10.0f, DROP_VEL = -5.0f;
constexpr int   GROUND_Y = 93, MIN_JUMP_Y = GROUND_Y - 30, MAX_JUMP_Y = 30;
constexpr int   CLEAR_STEPS = 90;
constexpr int   NIGHT_STEPS = 360;
constexpr int   INVERT_DISTANCE = 700;
constexpr int   MAX_OBSTACLES = 8;

struct Box { int x, y, w, h; };
inline bool overlap(const Box& a, const Box& b) {
  return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

enum Kind : uint8_t { CACTUS_SMALL, CACTUS_LARGE, PTERODACTYL };
struct TypeDef {
  int width, height, yPos[3], yCount;
  float multipleSpeed; int minGap; float minSpeed, speedOffset;
  Box boxes[5]; int boxCount;
};
static const TypeDef TYPES[] = {
  {17, 35, {105}, 1, 4, 120, 0, 0, {{0,7,5,27},{4,0,6,34},{10,4,7,14}}, 3},
  {25, 50, {90}, 1, 7, 120, 0, 0, {{0,12,7,38},{8,0,7,49},{13,10,10,38}}, 3},
  {46, 40, {100,75,50}, 3, 999, 150, 8.5f, 0.8f,
   {{15,15,16,5},{18,21,24,6},{2,14,4,3},{6,10,4,7},{10,8,6,9}}, 5},
};

struct Obstacle {
  Kind kind; float x, y, speedOffset; int size, width, gap; bool followed; Box boxes[5];
};

enum : uint8_t { SND_PRESS = 1, SND_HIT = 2, SND_SCORE = 4 };

struct Input { bool jumpPressed, jumpReleased, duckPressed, duckReleased; };

struct Game {
  enum State : uint8_t { WAITING, PLAYING, GAME_OVER } state = WAITING;

  float y = GROUND_Y, velocity = 0, speed = INITIAL_SPEED, distance = 0, highest = 0;
  bool jumping = false, ducking = false, speedDrop = false, reachedMin = false;
  bool night = false, newHigh = false;
  int steps = 0, nightSteps = 0, count = 0, history[2] = {-1, -1};
  Obstacle obstacles[MAX_OBSTACLES];
  uint8_t sounds = 0;
  uint32_t rng = 0x9e3779b9;

  uint32_t rand32() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  int randInt(int lo, int hi) { return lo >= hi ? lo : lo + rand32() % (hi - lo + 1); }

  static int score(float d) { return d > 0 ? (int)lroundf(d * 0.025f) : 0; }

  void restart() {
    state = PLAYING;
    y = GROUND_Y; velocity = 0; speed = INITIAL_SPEED; distance = 0;
    jumping = ducking = speedDrop = reachedMin = false;
    night = newHigh = false;
    steps = nightSteps = count = 0;
    history[0] = history[1] = -1;
    sounds |= SND_PRESS;
  }

  void startJump() {
    velocity = JUMP_VEL - speed / 10.0f;
    jumping = true;
    reachedMin = speedDrop = false;
    sounds |= SND_PRESS;
  }

  void endJump() {
    if (reachedMin && velocity < DROP_VEL) velocity = DROP_VEL;
  }

  void updateJump() {
    y += roundf(speedDrop ? velocity * 3.0f : velocity);
    velocity += GRAVITY;
    if (y < MIN_JUMP_Y || speedDrop) reachedMin = true;
    if (y < MAX_JUMP_Y || speedDrop) endJump();
    if (y > GROUND_Y) {
      y = GROUND_Y;
      velocity = 0;
      jumping = false;
      ducking = speedDrop;
      speedDrop = false;
    }
  }

  void addObstacle() {
    if (count >= MAX_OBSTACLES) return;
    int choices = speed >= TYPES[PTERODACTYL].minSpeed ? 3 : 2;
    int kind;
    do kind = randInt(0, choices - 1);
    while (history[0] == kind && history[1] == kind);
    history[1] = history[0];
    history[0] = kind;

    const TypeDef& t = TYPES[kind];
    Obstacle& o = obstacles[count++];
    o.kind = (Kind)kind;
    o.size = randInt(1, 3);
    if (o.size > 1 && t.multipleSpeed > speed) o.size = 1;
    o.width = t.width * o.size;
    o.x = GAME_WIDTH;
    o.y = t.yPos[randInt(0, t.yCount - 1)];
    o.speedOffset = t.speedOffset > 0 ? ((rand32() & 1) ? t.speedOffset : -t.speedOffset) : 0;
    for (int i = 0; i < t.boxCount; i++) o.boxes[i] = t.boxes[i];
    if (o.size > 1) {
      o.boxes[1].w = o.width - o.boxes[0].w - o.boxes[2].w;
      o.boxes[2].x = o.width - o.boxes[2].w;
    }
    int minGap = lroundf(o.width * speed + t.minGap * GAP_COEFFICIENT);
    o.gap = randInt(minGap, lroundf(minGap * MAX_GAP_COEFFICIENT));
    o.followed = false;
  }

  void updateObstacles() {
    for (int i = 0; i < count; i++) obstacles[i].x -= floorf(speed + obstacles[i].speedOffset);
    int kept = 0;
    for (int i = 0; i < count; i++)
      if (obstacles[i].x + obstacles[i].width > 0) obstacles[kept++] = obstacles[i];
    count = kept;

    if (count == 0) { addObstacle(); return; }
    Obstacle& last = obstacles[count - 1];
    if (!last.followed && last.x + last.width + last.gap < GAME_WIDTH) {
      last.followed = true;
      addObstacle();
    }
  }

  bool collides() const {
    if (count == 0) return false;
    const Obstacle& o = obstacles[0];
    const TypeDef& t = TYPES[o.kind];
    Box dinoBox = {TREX_X + 1, (int)y + 1,
                   (ducking ? TREX_WIDTH_DUCK : TREX_WIDTH) - 2, TREX_HEIGHT - 2};
    Box obsBox = {(int)o.x + 1, (int)o.y + 1, o.width - 2, t.height - 2};
    if (!overlap(dinoBox, obsBox)) return false;

    static const Box RUNNING[] = {{22,0,17,16},{1,18,30,9},{10,35,14,8},
                                  {1,24,29,5},{5,30,21,4},{9,34,15,4}};
    static const Box DUCKING[] = {{1,18,55,25}};
    const Box* parts = ducking ? DUCKING : RUNNING;
    int n = ducking ? 1 : 6;
    for (int i = 0; i < n; i++) {
      Box a = {parts[i].x + dinoBox.x, parts[i].y + dinoBox.y, parts[i].w, parts[i].h};
      for (int j = 0; j < t.boxCount; j++) {
        Box b = {o.boxes[j].x + obsBox.x, o.boxes[j].y + obsBox.y, o.boxes[j].w, o.boxes[j].h};
        if (overlap(a, b)) return true;
      }
    }
    return false;
  }

  void updateNight() {
    if (nightSteps > 0) {
      if (++nightSteps > NIGHT_STEPS) { nightSteps = 0; night = false; }
    } else {
      int s = score(distance);
      if (s > 0 && s % INVERT_DISTANCE == 0) { nightSteps = 1; night = !night; }
    }
  }

  void step(const Input& in) {
    sounds = 0;
    if (state == WAITING) {
      if (!in.jumpPressed) return;
      restart();
      startJump();
    } else if (state == GAME_OVER) {
      return;
    } else {
      if (in.jumpPressed && !jumping && !ducking) startJump();
      if (in.jumpReleased) endJump();
      if (in.duckPressed) {
        if (jumping) { speedDrop = true; velocity = 1.0f; }
        else ducking = true;
      }
      if (in.duckReleased) speedDrop = ducking = false;
    }

    steps++;
    if (jumping) updateJump();
    if (steps > CLEAR_STEPS) updateObstacles();

    if (collides()) {
      state = GAME_OVER;
      sounds |= SND_HIT;
      if (distance > highest) { highest = distance; newHigh = true; }
      return;
    }
    int before = score(distance);
    distance += speed;
    if (speed < MAX_SPEED) speed += ACCELERATION;
    if (score(distance) / 100 > before / 100) sounds |= SND_SCORE;
    updateNight();
  }
};

}
