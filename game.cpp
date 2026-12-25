#include "game.h"
#include "gfx.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

using gfx::rgb;

// ---------------------------------------------------------------- palette
static const uint16_t BLACK = 0, WHITE = rgb(255,255,255), YELLOW = rgb(252,238,10),
  CYAN = rgb(0,240,255), PINK = rgb(255,42,109), RED = rgb(230,40,50), GREEN = rgb(60,255,140),
  PURPLE = rgb(150,70,255), ORANGE = rgb(255,140,20), GREY = rgb(120,125,150), DGREY = rgb(50,52,70),
  BG = rgb(10,8,24), GRID = rgb(32,24,62), PANEL = rgb(18,14,40);

// ---------------------------------------------------------------- cyberware
enum { SANDY, MANTIS, RELIC, LAUNCHER, ARMOR, TENDONS, KEREN, OPTICS, HEART, NCW };
struct Ware { const char* name; const char* desc; int maxLv; int cost; };
static const Ware WARE[NCW] = {
  {"SANDEVISTAN",  "PRESS KNOB: SLOW TIME",        5, 150},
  {"MANTIS BLADES","AUTO SLASH WHERE YOU HEAD",    5, 120},
  {"RELIC CHIP",   "RED GLITCH SURGE CHAINS FOES",   5, 140},
  {"ARM LAUNCHER", "FIRES HOMING ROCKETS",         5, 180},
  {"SUBDERMAL",    "TAKE LESS DAMAGE",             5, 100},
  {"LYNX TENDONS", "MOVE FASTER",                  5,  80},
  {"KERENZIKOV",   "CHANCE TO DODGE HITS",         5, 110},
  {"HAWK OPTICS",  "MORE GUN DAMAGE AND RANGE",    5,  90},
  {"SECOND HEART", "REVIVE ONCE PER RUN",          1, 600},
};

struct Save {
  uint32_t magic;
  uint32_t creds, runs, kills, wins, bestTime, bestKills;
  uint8_t lv[NCW];
};
static const uint32_t MAGIC = 0x43535731;
static Save sv;
static void persist() { plat_save(&sv, sizeof(sv)); }
static int price(int i) { return WARE[i].cost * (sv.lv[i] + 1); }

// ---------------------------------------------------------------- upgrades found during a run
enum { U_GUN, U_RATE, U_DRONE, U_PULSE, U_NADE, U_DMG, U_SPEED, U_MAGNET, U_HP, U_HEAL, NUP };
struct Up { const char* name; const char* desc; int maxLv; };
static const Up UP[NUP] = {
  {"SPREAD SHOT", "+1 BULLET", 4},      {"OVERCLOCK", "SHOOT FASTER", 5},
  {"ORBIT DRONE", "+1 SPINNING DRONE", 4}, {"EMP PULSE", "SHOCKWAVE RING", 5},
  {"FRAG TOSS", "EXPLODING GRENADES", 5},  {"HOT ROUNDS", "+20% ALL DAMAGE", 5},
  {"SYNTH LEGS", "+10% SPEED", 4},         {"MAG COIL", "BIGGER PICKUP RANGE", 4},
  {"PLATING", "+25 MAX HP", 5},            {"MAXDOC", "HEAL 40 HP", 99},
};

// ---------------------------------------------------------------- world
struct Enemy { bool on; uint8_t type; float x, y, hp, max, hit, cd, orb; };
struct Shot { uint8_t type; float x, y, vx, vy, life, dmg; };   // 0 none 1 bullet 2 rocket 3 nade 4 enemy
struct Gem { uint8_t val; float x, y; bool pulled; };            // val 0 = empty, 100 = health, 101 = cred chip
struct Fx { uint8_t type; float x, y, x2, y2, life; uint16_t col; };  // 1 spark 2 zap 3 ring 4 slash
static const int NE = 110, NS = 90, NG = 160, NF = 90;
static Enemy en[NE];
static Shot sh[NS];
static Gem gem[NG];
static Fx fx[NF];

enum State { MENU, STATS, SHOP, HELP, PLAY, LEVELUP, PAUSE, OVER };
static State state = MENU;
static int menuSel = 0, shopSel = 0, choice[3], nChoice = 0, pickSel = 0;
static float uiTime = 0, lockT = 0;

static struct Run {
  float px, py, ang, hp, maxHp, t, spawnT, gunT, nadeT, pulseT, mantisT, relicT, rocketT;
  float sandyT, sandyCd, hurtT, droneA, msgT, trailT;
  float trail[6][2];
  int level, xp, need, kills, creds, bosses, up[NUP], earned;
  bool stopped, revived, won, bossAlive;
  const char* msg;
} r;

static uint32_t rng = 1;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float frand() { return (rnd() & 0xFFFF) / 65535.0f; }

// ---------------------------------------------------------------- derived stats
static float stDamage() { return (1 + 0.2f * r.up[U_DMG]); }
static float stGunDmg() { return 10 * (1 + 0.15f * sv.lv[OPTICS]) * stDamage(); }
static float stRange()  { return 95 + 8 * sv.lv[OPTICS]; }
static float stRate()   { return 0.55f * powf(0.85f, r.up[U_RATE]); }
static float stSpeed()  { return 46 * (1 + 0.07f * sv.lv[TENDONS] + 0.10f * r.up[U_SPEED]); }
static float stArmor()  { return 0.09f * sv.lv[ARMOR]; }
static float stDodge()  { return 0.07f * sv.lv[KEREN]; }
static float stMagnet() { return 30 + 16 * r.up[U_MAGNET]; }
static float sandyDur() { return 2.0f + 0.6f * sv.lv[SANDY]; }
static float sandyCool(){ return 17.0f - 1.6f * sv.lv[SANDY]; }

static void addFx(uint8_t type, float x, float y, float x2, float y2, float life, uint16_t col) {
  for (int i = 0; i < NF; i++)
    if (!fx[i].type) { fx[i] = {type, x, y, x2, y2, life, col}; return; }
}
static void burst(float x, float y, uint16_t col, int n) {
  for (int i = 0; i < n; i++)
    addFx(1, x, y, (frand() - .5f) * 90, (frand() - .5f) * 90, 0.15f + frand() * 0.25f, col);
}
static void say(const char* m) { r.msg = m; r.msgT = 2.0f; }
static void dropGem(float x, float y, uint8_t val) {
  for (int i = 0; i < NG; i++)
    if (!gem[i].val) { gem[i] = {val, x, y, false}; return; }
  for (int i = 0; i < NG; i++)  // full: fold the XP into an existing gem
    if (gem[i].val < 90) { if (val < 90) gem[i].val = (uint8_t)(gem[i].val + val); else gem[i] = {val, x, y, false}; return; }
}
static void addShot(uint8_t type, float x, float y, float vx, float vy, float life, float dmg) {
  for (int i = 0; i < NS; i++)
    if (!sh[i].type) { sh[i] = {type, x, y, vx, vy, life, dmg}; return; }
}

// enemy types: 0 punk, 1 wasp drone, 2 brute, 3 gunner, 4 boss
static const float E_HP[5]  = {16, 9, 70, 26, 700};
static const float E_SPD[5] = {22, 40, 15, 18, 20};
static const float E_DMG[5] = {7, 5, 16, 8, 25};
static const int   E_RAD[5] = {5, 4, 8, 5, 13};

static void spawn(uint8_t type) {
  int slot = -1;
  for (int i = 0; i < NE; i++)
    if (!en[i].on) { slot = i; break; }
  if (slot < 0) {
    if (type != 4) return;
    slot = 0;
  }
  float a = frand() * 6.2832f, d = 190 + frand() * 30;
  float hp = E_HP[type] * (1 + r.t / 110.0f) * (type == 4 ? (1 + r.bosses * 1.1f) : 1);
  en[slot] = {true, type, r.px + cosf(a) * d, r.py + sinf(a) * d * 0.75f, hp, hp, 0, 1.5f, 0};
}

static void hurtEnemy(Enemy& e, float dmg) {
  if (!e.on) return;
  e.hp -= dmg;
  e.hit = 0.08f;
  if (e.hp > 0) return;
  e.on = false;
  r.kills++;
  burst(e.x, e.y, e.type == 1 ? CYAN : PINK, e.type == 4 ? 30 : 4);
  if (e.type == 4) {
    r.bossAlive = false;
    r.creds += 100;
    for (int i = 0; i < 14; i++) dropGem(e.x + frand() * 30 - 15, e.y + frand() * 30 - 15, 4);
    dropGem(e.x, e.y, 100);
    if (r.bosses >= 3 && !r.won) { r.won = true; r.creds += 250; say("CITY BOSS DOWN! ENDLESS MODE"); }
    else say("BOSS FLATLINED +100");
  } else {
    dropGem(e.x, e.y, e.type == 2 ? 5 : e.type == 3 ? 3 : 1);
    if (rnd() % 14 == 0) dropGem(e.x + 4, e.y + 2, 101);
    if (rnd() % 90 == 0) dropGem(e.x - 4, e.y + 2, 100);
  }
}

static int nearest(float x, float y, float range, const bool* skip = nullptr) {
  int best = -1;
  float bd = range * range;
  for (int i = 0; i < NE; i++) {
    if (!en[i].on || (skip && skip[i])) continue;
    float dx = en[i].x - x, dy = en[i].y - y, d = dx * dx + dy * dy;
    if (d < bd) { bd = d; best = i; }
  }
  return best;
}
static void areaHit(float x, float y, float rad, float dmg) {
  for (int i = 0; i < NE; i++) {
    if (!en[i].on) continue;
    float dx = en[i].x - x, dy = en[i].y - y, rr = rad + E_RAD[en[i].type];
    if (dx * dx + dy * dy < rr * rr) hurtEnemy(en[i], dmg);
  }
}

static void endRun() {
  r.earned = r.creds + r.kills / 10 + (int)(r.t / 5);
  sv.creds += r.earned;
  sv.runs++;
  sv.kills += r.kills;
  if ((uint32_t)r.t > sv.bestTime) sv.bestTime = (uint32_t)r.t;
  if ((uint32_t)r.kills > sv.bestKills) sv.bestKills = r.kills;
  if (r.won) sv.wins++;
  persist();
  state = OVER;
  lockT = 1.0f;
}

static void damagePlayer(float d) {
  if (r.hurtT > 0) return;
  if (frand() < stDodge()) { r.hurtT = 0.35f; burst(r.px, r.py, CYAN, 6); return; }
  r.hp -= d * (1 - stArmor()) * (0.55f + fminf(r.t / 200.0f, 0.55f));  // gentle first minute
  r.hurtT = 0.55f;
  burst(r.px, r.py, RED, 6);
  if (r.hp > 0) return;
  if (sv.lv[HEART] && !r.revived) {
    r.revived = true;
    r.hp = r.maxHp * 0.6f;
    r.hurtT = 2.0f;
    areaHit(r.px, r.py, 90, 200);
    addFx(3, r.px, r.py, 90, 0, 0.5f, RED);
    say("SECOND HEART KICKS IN");
  } else {
    r.hp = 0;
    endRun();
  }
}

static void startRun() {
  memset(en, 0, sizeof(en));
  memset(sh, 0, sizeof(sh));
  memset(gem, 0, sizeof(gem));
  memset(fx, 0, sizeof(fx));
  memset(&r, 0, sizeof(r));
  r.ang = -1.5708f;
  r.maxHp = r.hp = 100;
  r.level = 1;
  r.need = 5;
  say("SURVIVE. 3 BOSSES AT 1:00 2:30 4:00");
  for (int i = 0; i < 9; i++) spawn(0);
  state = PLAY;
}

static void rollChoices() {
  int pool[NUP], n = 0;
  for (int i = 0; i < U_HEAL; i++)
    if (r.up[i] < UP[i].maxLv) pool[n++] = i;
  nChoice = 0;
  while (nChoice < 3 && n > 0) {
    int k = rnd() % n;
    choice[nChoice++] = pool[k];
    pool[k] = pool[--n];
  }
  if (nChoice < 3) choice[nChoice++] = U_HEAL;
  pickSel = 0;
}

static void takeUpgrade(int u) {
  if (u == U_HEAL) r.hp = fminf(r.maxHp, r.hp + 40);
  else {
    r.up[u]++;
    if (u == U_HP) { r.maxHp += 25; r.hp += 25; }
  }
}

// ---------------------------------------------------------------- simulation
static void stepPlay(float dt, const Input& in) {
  r.ang += in.turn * 0.3927f;  // 16 headings per full turn
  if (in.back) r.stopped = !r.stopped;
  if (in.turn) r.stopped = false;
  if (in.hold) { state = PAUSE; return; }
  if (in.press && sv.lv[SANDY] && r.sandyCd <= 0 && r.sandyT <= 0) {
    r.sandyT = sandyDur();
    say("SANDEVISTAN");
  }

  float slow = 1.0f;
  if (r.sandyT > 0) {
    slow = 0.2f;
    r.sandyT -= dt;
    if (r.sandyT <= 0) r.sandyCd = sandyCool();
  } else if (r.sandyCd > 0) r.sandyCd -= dt;
  float wdt = dt * slow;  // world time; the player keeps real time

  r.t += wdt;
  if (r.hurtT > 0) r.hurtT -= dt;
  if (r.msgT > 0) r.msgT -= dt;

  if (!r.stopped) {
    float sp = stSpeed() * (r.sandyT > 0 ? 1.35f : 1.0f);
    r.px += cosf(r.ang) * sp * dt;
    r.py += sinf(r.ang) * sp * dt;
  }
  r.trailT -= dt;
  if (r.trailT <= 0) {
    r.trailT = 0.07f;
    memmove(r.trail[1], r.trail[0], sizeof(r.trail[0]) * 5);
    r.trail[0][0] = r.px;
    r.trail[0][1] = r.py;
  }

  // spawning ramps up over time
  r.spawnT -= wdt;
  if (r.spawnT <= 0) {
    r.spawnT = fmaxf(0.11f, 0.75f - r.t * 0.0033f) * (r.bossAlive ? 2.0f : 1.0f);
    int roll = rnd() % 100;
    uint8_t type = 0;
    if (r.t > 150 && roll < 14) type = 2;
    else if (r.t > 90 && roll < 30) type = 3;
    else if (r.t > 35 && roll < 55) type = 1;
    else if (r.t > 70 && roll > 95) type = 2;
    spawn(type);
  }
  static const float BOSS_AT[3] = {60, 150, 240};
  float nextBoss = r.bosses < 3 ? BOSS_AT[r.bosses] : 240 + (r.bosses - 2) * 75;
  if (r.t >= nextBoss && !r.bossAlive) {
    spawn(4);
    r.bosses++;
    r.bossAlive = true;
    say("!! SECURITY MECH INBOUND !!");
  }

  // --- weapons ---
  float dmg = stDamage();
  r.gunT -= dt;
  if (r.gunT <= 0) {
    int t = nearest(r.px, r.py, stRange());
    if (t >= 0) {
      float a = atan2f(en[t].y - r.py, en[t].x - r.px);
      int n = 1 + r.up[U_GUN];
      for (int i = 0; i < n; i++) {
        float b = a + (i - (n - 1) * 0.5f) * 0.17f;
        addShot(1, r.px, r.py, cosf(b) * 190, sinf(b) * 190, stRange() / 160.0f, stGunDmg());
      }
      r.gunT = stRate();
    }
  }
  if (sv.lv[MANTIS]) {
    r.mantisT -= dt;
    float reach = 24 + 3 * sv.lv[MANTIS];
    if (r.mantisT <= 0 && nearest(r.px, r.py, reach + 8) >= 0) {
      r.mantisT = 0.95f - 0.09f * sv.lv[MANTIS];
      for (int i = 0; i < NE; i++) {
        if (!en[i].on) continue;
        float dx = en[i].x - r.px, dy = en[i].y - r.py, d = sqrtf(dx * dx + dy * dy);
        if (d > reach + E_RAD[en[i].type]) continue;
        // wide frontal arc, plus anything already touching you
        if (d < 12 || dx * cosf(r.ang) + dy * sinf(r.ang) > d * -0.2f) hurtEnemy(en[i], (16 + 9 * sv.lv[MANTIS]) * dmg);
      }
      addFx(4, r.px, r.py, r.ang, reach, 0.14f, ORANGE);
    }
  }
  if (sv.lv[RELIC]) {
    r.relicT -= dt;
    if (r.relicT <= 0) {
      bool used[NE] = {false};
      float x = r.px, y = r.py;
      for (int j = 0; j < 1 + sv.lv[RELIC]; j++) {
        int t = nearest(x, y, j ? 60 : 100, used);
        if (t < 0) break;
        used[t] = true;
        addFx(2, x, y, en[t].x, en[t].y, 0.16f, RED);
        x = en[t].x; y = en[t].y;
        hurtEnemy(en[t], (12 + 4 * sv.lv[RELIC]) * dmg);
      }
      r.relicT = 2.6f - 0.25f * sv.lv[RELIC];
    }
  }
  if (sv.lv[LAUNCHER]) {
    r.rocketT -= dt;
    if (r.rocketT <= 0 && nearest(r.px, r.py, 140) >= 0) {
      r.rocketT = 3.4f - 0.35f * sv.lv[LAUNCHER];
      addShot(2, r.px, r.py, cosf(r.ang) * 80, sinf(r.ang) * 80, 2.5f, (25 + 10 * sv.lv[LAUNCHER]) * dmg);
    }
  }
  if (r.up[U_NADE]) {
    r.nadeT -= dt;
    if (r.nadeT <= 0) {
      r.nadeT = 3.0f - 0.3f * r.up[U_NADE];
      float a = frand() * 6.2832f;
      int t = nearest(r.px, r.py, 100);
      if (t >= 0) a = atan2f(en[t].y - r.py, en[t].x - r.px) + frand() * 0.6f - 0.3f;
      addShot(3, r.px, r.py, cosf(a) * 85, sinf(a) * 85, 0.7f, (18 + 7 * r.up[U_NADE]) * dmg);
    }
  }
  if (r.up[U_PULSE]) {
    r.pulseT -= dt;
    if (r.pulseT <= 0) {
      float rad = 34 + 8 * r.up[U_PULSE];
      r.pulseT = 3.6f - 0.3f * r.up[U_PULSE];
      areaHit(r.px, r.py, rad, (9 + 5 * r.up[U_PULSE]) * dmg);
      addFx(3, r.px, r.py, rad, 0, 0.3f, CYAN);
    }
  }
  r.droneA += dt * 3.2f;
  for (int d = 0; d < r.up[U_DRONE]; d++) {
    float a = r.droneA + d * 6.2832f / r.up[U_DRONE];
    float x = r.px + cosf(a) * 27, y = r.py + sinf(a) * 27;
    for (int i = 0; i < NE; i++) {
      if (!en[i].on || en[i].orb > 0) continue;
      float dx = en[i].x - x, dy = en[i].y - y, rr = E_RAD[en[i].type] + 4;
      if (dx * dx + dy * dy < rr * rr) { en[i].orb = 0.4f; hurtEnemy(en[i], 12 * dmg); }
    }
  }

  // --- enemies ---
  for (int i = 0; i < NE; i++) {
    Enemy& e = en[i];
    if (!e.on) continue;
    float dx = r.px - e.x, dy = r.py - e.y, d = sqrtf(dx * dx + dy * dy) + 0.01f;
    float sp = E_SPD[e.type] * (1 + fminf(r.t / 500.0f, 0.5f));
    if (e.type == 3 && d < 70) sp = 0;
    e.x += dx / d * sp * wdt;
    e.y += dy / d * sp * wdt;
    if (e.hit > 0) e.hit -= dt;
    if (e.orb > 0) e.orb -= dt;
    if (d > 320) {  // left far behind: bring it back around
      e.x = r.px + dx / d * 200;
      e.y = r.py + dy / d * 160;
    }
    if (e.type == 3 || e.type == 4) {
      e.cd -= wdt;
      if (e.cd <= 0 && d < 150) {
        float a = atan2f(dy, dx);
        if (e.type == 3) { addShot(4, e.x, e.y, cosf(a) * 70, sinf(a) * 70, 2.6f, E_DMG[3]); e.cd = 2.4f; }
        else {
          for (int k = 0; k < 10; k++)
            addShot(4, e.x, e.y, cosf(a + k * 0.628f) * 55, sinf(a + k * 0.628f) * 55, 3.0f, 10);
          e.cd = 2.8f;
        }
      }
    }
    if (d < E_RAD[e.type] + 4) damagePlayer(E_DMG[e.type]);
    if (state != PLAY) return;
    // cheap separation so the swarm doesn't stack on one pixel
    int j = (i + 1 + (rnd() % 7)) % NE;
    if (j != i && en[j].on) {
      float sx = e.x - en[j].x, sy = e.y - en[j].y;
      if (sx * sx + sy * sy < 49) { e.x += sx * 0.15f; e.y += sy * 0.15f; }
    }
  }

  // --- projectiles ---
  for (int i = 0; i < NS; i++) {
    Shot& s = sh[i];
    if (!s.type) continue;
    float st = s.type == 4 ? wdt : dt;
    if (s.type == 2) {
      int t = nearest(s.x, s.y, 140);
      if (t >= 0) {
        float a = atan2f(en[t].y - s.y, en[t].x - s.x);
        s.vx += (cosf(a) * 130 - s.vx) * fminf(1.0f, 6 * st);
        s.vy += (sinf(a) * 130 - s.vy) * fminf(1.0f, 6 * st);
      }
    }
    s.x += s.vx * st;
    s.y += s.vy * st;
    s.life -= st;
    bool boom = false;
    if (s.type == 4) {
      float dx = s.x - r.px, dy = s.y - r.py;
      if (dx * dx + dy * dy < 25) { damagePlayer(s.dmg); s.type = 0; }
    } else if (s.type != 3) {
      int t = nearest(s.x, s.y, 16);
      if (t >= 0) {
        float dx = en[t].x - s.x, dy = en[t].y - s.y, rr = E_RAD[en[t].type] + 2;
        if (dx * dx + dy * dy < rr * rr) {
          if (s.type == 1) { hurtEnemy(en[t], s.dmg); s.type = 0; }
          else boom = true;
        }
      }
    }
    if (state != PLAY) return;
    if (s.type && s.life <= 0) {
      if (s.type == 2 || s.type == 3) boom = true;
      else s.type = 0;
    }
    if (boom) {
      areaHit(s.x, s.y, 24, s.dmg);
      addFx(3, s.x, s.y, 24, 0, 0.22f, ORANGE);
      burst(s.x, s.y, YELLOW, 8);
      s.type = 0;
    }
  }

  // --- pickups ---
  for (int i = 0; i < NG; i++) {
    Gem& g = gem[i];
    if (!g.val) continue;
    float dx = r.px - g.x, dy = r.py - g.y, d = sqrtf(dx * dx + dy * dy) + 0.01f;
    if (d < stMagnet()) g.pulled = true;
    if (g.pulled) { float v = fminf(d, 170 * dt); g.x += dx / d * v; g.y += dy / d * v; }
    if (d < 6) {
      if (g.val == 100) r.hp = fminf(r.maxHp, r.hp + 30);
      else if (g.val == 101) r.creds += 5;
      else r.xp += g.val;
      g.val = 0;
    }
  }
}

static void stepFx(float dt) {
  for (int i = 0; i < NF; i++) {
    Fx& f = fx[i];
    if (!f.type) continue;
    if (f.type == 1) { f.x += f.x2 * dt; f.y += f.y2 * dt; }
    f.life -= dt;
    if (f.life <= 0) f.type = 0;
  }
}

// ---------------------------------------------------------------- public update
void gameInit(uint32_t seed) {
  rng = seed | 1;
  if (!plat_load(&sv, sizeof(sv)) || sv.magic != MAGIC) {
    memset(&sv, 0, sizeof(sv));
    sv.magic = MAGIC;
    sv.creds = 300;  // starter money so the shop isn't empty on day one
    persist();
  }
  memset(&r, 0, sizeof(r));
  r.maxHp = 100;
  state = MENU;
}

static int wrap(int v, int n) { return ((v % n) + n) % n; }

void gameUpdate(float dt, const Input& in) {
  uiTime += dt;
  if (lockT > 0) lockT -= dt;
  switch (state) {
    case MENU:
      menuSel = wrap(menuSel + in.turn, 4);
      if (in.press) {
        if (menuSel == 0) startRun();
        else if (menuSel == 1) { memset(&r, 0, sizeof(r)); r.maxHp = 100; state = STATS; }
        else if (menuSel == 2) state = SHOP;
        else state = HELP;
      }
      break;
    case STATS:
    case HELP:
      if (in.press || in.back || in.hold) state = MENU;
      break;
    case SHOP:
      shopSel = wrap(shopSel + in.turn, NCW);
      if (in.press && sv.lv[shopSel] < WARE[shopSel].maxLv && sv.creds >= (uint32_t)price(shopSel)) {
        sv.creds -= price(shopSel);
        sv.lv[shopSel]++;
        persist();
      }
      if (in.back || in.hold) state = MENU;
      break;
    case PLAY:
      stepPlay(dt, in);
      stepFx(dt);
      if (state == PLAY && r.xp >= r.need) {
        r.xp -= r.need;
        r.level++;
        r.need = 4 + r.level * 3 + r.level * r.level / 5;
        rollChoices();
        state = LEVELUP;
        lockT = 0.5f;  // ignore an accidental click
      }
      break;
    case LEVELUP:
      pickSel = wrap(pickSel + in.turn, nChoice);
      if (in.press && lockT <= 0) { takeUpgrade(choice[pickSel]); state = PLAY; }
      break;
    case PAUSE:
      if (in.press) state = PLAY;
      if (in.back) endRun();  // quit, keep what you earned
      break;
    case OVER:
      if (lockT <= 0 && (in.press || in.back)) state = MENU;
      break;
  }
}

// ---------------------------------------------------------------- art (original pixel sprites)
static const char* const HERO_A[] = {
  "...TTTT...", "..TTTTTT..", "..TSSSST..", "..SVVVVS..", "...SSSS...", "..JJYYJJ..", ".SJJYYJJS.", ".C.JJJJ.C.", "...PPPP...", "...PP.PP..", "..BB...BB."};
static const char* const HERO_B[] = {
  "...TTTT...", "..TTTTTT..", "..TSSSST..", "..SVVVVS..", "...SSSS...", "..JJYYJJ..", ".SJJYYJJS.", ".C.JJJJ.C.", "...PPPP...", "...PPPP...", "....BBB..."};
static const char* const PUNK[] = {
  "...MM....", "..MMMM...", "..SSSS...", "..SESES..", "..RRRRR..", ".SRRKRRS.", "..RRRRR..", "..KK.KK..", "..KK.KK.."};
static const char* const WASP[] = {
  "CC.....CC", ".CC...CC.", "..GGGGG..", ".GGEEEGG.", "..GGGGG..", "...G.G..."};
static const char* const BRUTE[] = {
  "....KKKKK....", "...KSSSSSK...", "...SEESEES...", ".OOOSSSSSOOO.", "OOOOOOOOOOOOO", "OOKOOOOOOOKOO", "SS.OOKKKOO.SS", "SS.OOOOOOO.SS", "SS.OOOOOOO.SS", "...KK...KK...", "..KKK...KKK.."};
static const char* const GUNNER[] = {
  "...KKKK...", "..KKKKKK..", "..KEEEEK..", "..PPPPPP..", ".PPPKKPPP.", ".GGGGGGPP.", "..PPPPPP..", "..KK..KK..", "..KK..KK.."};
static const char* const MECH[] = {
  "......KKKKKKKKKKK......", ".....KBBBBBBBBBBBK.....", "....KBBEEBBBBBEEBBK....", "....KBBEEBBBBBEEBBK....", "GG..KBBBBBBBBBBBBBK..GG", "GGGGKKKKKKYKKKKKKKGGGG.", "GGGBBBBBBYYYBBBBBBBGGG.", "GG.BBBBBBBYBBBBBBBB.GG.", "GG.BBKBBBBBBBBBKBBB.GG.", "RR..BBBBBBBBBBBBBB..RR.", "....KKKKK.....KKKKK....", "...BBBB.........BBBB...", "...BBB...........BBB...", "..KKKKK.........KKKKK.."};

static const char KEYS[] = "TSVJYCPBMERKGO";
static const uint16_t COLS[] = {rgb(40,220,200), rgb(240,190,160), CYAN, rgb(130,60,210), YELLOW,
  GREY, rgb(60,70,120), rgb(210,210,230), rgb(60,255,120), RED, rgb(190,30,60), rgb(30,30,40),
  GREY, rgb(200,110,40)};

static void drawEnemy(const Enemy& e, int x, int y) {
  int tint = e.hit > 0 ? (int)WHITE : -1;
  bool flip = e.x > r.px;
  switch (e.type) {
    case 0: gfx::sprite(x, y, PUNK, 9, KEYS, COLS, flip, tint); break;
    case 1: gfx::sprite(x, y + (((int)(uiTime * 12)) & 1), WASP, 6, KEYS, COLS, false, tint); break;
    case 2: gfx::sprite(x, y, BRUTE, 11, KEYS, COLS, flip, tint); break;
    case 3: gfx::sprite(x, y, GUNNER, 9, KEYS, COLS, flip, tint); break;
    default: gfx::sprite(x, y, MECH, 14, KEYS, COLS, false, tint);
  }
}

static void drawHero(int x, int y, int tint, bool flip, bool step) {
  gfx::sprite(x, y, step ? HERO_B : HERO_A, 11, KEYS, COLS, flip, tint);
}

// ---------------------------------------------------------------- drawing
static void drawWorld() {
  int camx = (int)floorf(r.px) - gfx::W / 2, camy = (int)floorf(r.py) - gfx::H / 2;
  gfx::clear(BG);
  // rooftops with lit windows, placed by a hash so the city is endless
  const int C = 64;
  for (int cy = (int)floorf(camy / (float)C); cy * C < camy + gfx::H; cy++)
    for (int cx = (int)floorf(camx / (float)C); cx * C < camx + gfx::W; cx++) {
      uint32_t h = ((uint32_t)cx * 73856093u) ^ ((uint32_t)cy * 19349663u);
      h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
      int x = cx * C - camx, y = cy * C - camy;
      if (h % 3 == 0) {
        int w = 24 + (h >> 4) % 24, ht = 20 + (h >> 9) % 24;
        gfx::rect(x + 8, y + 8, w, ht, rgb(17,13,36));
        uint16_t edge = (h >> 14) & 1 ? rgb(80,24,80) : rgb(16,70,90);
        gfx::frame(x + 8, y + 8, w, ht, edge);
        for (int i = 0; i < 6; i++)
          gfx::rect(x + 12 + (i % 3) * 7, y + 13 + (i / 3) * 7, 3, 2, (h >> (16 + i)) & 1 ? rgb(90,80,30) : rgb(30,26,54));
      }
      gfx::rect(x, y, C, 1, GRID);
      gfx::rect(x, y, 1, C, GRID);
    }

  for (int i = 0; i < NG; i++) {
    if (!gem[i].val) continue;
    int x = (int)gem[i].x - camx, y = (int)gem[i].y - camy;
    if (gem[i].val == 100) { gfx::rect(x - 3, y - 1, 7, 3, GREEN); gfx::rect(x - 1, y - 3, 3, 7, GREEN); }
    else if (gem[i].val == 101) { gfx::rect(x - 2, y - 2, 5, 5, YELLOW); gfx::pixel(x, y, BLACK); }
    else {
      uint16_t c = gem[i].val >= 4 ? PINK : gem[i].val >= 2 ? GREEN : CYAN;
      gfx::line(x - 2, y, x, y - 2, c); gfx::line(x, y - 2, x + 2, y, c);
      gfx::line(x + 2, y, x, y + 2, c); gfx::line(x, y + 2, x - 2, y, c);
      gfx::pixel(x, y, WHITE);
    }
  }

  int hx = (int)r.px - camx, hy = (int)r.py - camy;
  if (r.sandyT > 0) {  // rainbow-ish afterimages
    static const uint16_t G[5] = {CYAN, GREEN, rgb(60,120,255), PURPLE, PINK};
    for (int i = 4; i >= 0; i--)
      drawHero((int)r.trail[i + 1][0] - camx, (int)r.trail[i + 1][1] - camy, G[i], cosf(r.ang) < 0, false);
  }

  for (int i = 0; i < NE; i++)
    if (en[i].on) {
      int x = (int)en[i].x - camx, y = (int)en[i].y - camy;
      if (x > -16 && x < gfx::W + 16 && y > -16 && y < gfx::H + 16) drawEnemy(en[i], x, y);
    }

  // heading marker
  float ca = cosf(r.ang), sa = sinf(r.ang);
  gfx::line(hx + (int)(ca * 11), hy + (int)(sa * 11), hx + (int)(ca * 15), hy + (int)(sa * 15), r.stopped ? GREY : YELLOW);
  if (r.hurtT <= 0 || ((int)(uiTime * 16) & 1))
    drawHero(hx, hy, -1, ca < 0, !r.stopped && ((int)(uiTime * 8) & 1));

  for (int d = 0; d < r.up[U_DRONE]; d++) {
    float a = r.droneA + d * 6.2832f / r.up[U_DRONE];
    int x = hx + (int)(cosf(a) * 27), y = hy + (int)(sinf(a) * 27);
    gfx::disc(x, y, 3, GREY); gfx::pixel(x, y, CYAN); gfx::line(x - 5, y, x + 5, y, CYAN);
  }

  for (int i = 0; i < NS; i++) {
    if (!sh[i].type) continue;
    int x = (int)sh[i].x - camx, y = (int)sh[i].y - camy;
    if (sh[i].type == 1) { gfx::line(x, y, x - (int)(sh[i].vx * 0.025f), y - (int)(sh[i].vy * 0.025f), YELLOW); gfx::pixel(x, y, WHITE); }
    else if (sh[i].type == 2) { gfx::disc(x, y, 2, ORANGE); gfx::line(x, y, x - (int)(sh[i].vx * 0.06f), y - (int)(sh[i].vy * 0.06f), RED); }
    else if (sh[i].type == 3) { gfx::disc(x, y, 2, GREEN); gfx::pixel(x, y, WHITE); }
    else { gfx::disc(x, y, 2, PINK); gfx::pixel(x, y, WHITE); }
  }

  for (int i = 0; i < NF; i++) {
    const Fx& f = fx[i];
    if (!f.type) continue;
    int x = (int)f.x - camx, y = (int)f.y - camy;
    if (f.type == 1) gfx::rect(x, y, 2, 2, f.col);
    else if (f.type == 2) {
      int x2 = (int)f.x2 - camx, y2 = (int)f.y2 - camy;
      int mx = (x + x2) / 2 + (int)(rnd() % 9) - 4, my = (y + y2) / 2 + (int)(rnd() % 9) - 4;
      gfx::line(x, y, mx, my, f.col); gfx::line(mx, my, x2, y2, f.col);
      gfx::frame(x2 - 4, y2 - 4, 9, 9, f.col);
    } else if (f.type == 3) {
      int rad = (int)(f.x2 * (1.0f - f.life * 1.8f));
      if (rad < 4) rad = 4;
      gfx::circle(x, y, rad, f.col); gfx::circle(x, y, rad - 2, f.col);
    } else {
      float base = f.x2, reach = f.y2;
      for (float a = -1.5f; a < 1.5f; a += 0.06f) {
        float k = 1.0f - fabsf(a) / 2.4f;
        gfx::line(x + (int)(cosf(base + a) * reach * k * 0.75f), y + (int)(sinf(base + a) * reach * k * 0.75f),
                  x + (int)(cosf(base + a) * reach), y + (int)(sinf(base + a) * reach),
                  fabsf(a) < 0.5f ? WHITE : f.col);
      }
    }
  }
}

static void bar(int x, int y, int w, int h, float frac, uint16_t c) {
  gfx::rect(x, y, w, h, DGREY);
  if (frac > 0) gfx::rect(x, y, (int)(w * fminf(frac, 1.0f)), h, c);
}
static void timeStr(char* b, size_t n, int s) { snprintf(b, n, "%d:%02d", s / 60, s % 60); }

static void drawHud() {
  char b[40];
  bar(0, 0, gfx::W, 3, r.xp / (float)r.need, CYAN);
  bar(4, 6, 80, 5, r.hp / r.maxHp, r.hp < r.maxHp * 0.3f ? RED : GREEN);
  snprintf(b, sizeof(b), "LV%d", r.level);
  gfx::text(88, 5, b, WHITE);
  timeStr(b, sizeof(b), (int)r.t);
  gfx::textC(160, 6, b, YELLOW, 2);
  snprintf(b, sizeof(b), "KILLS %d", r.kills);
  gfx::text(316 - gfx::textW(b), 6, b, PINK);
  snprintf(b, sizeof(b), "$%d", r.creds);
  gfx::text(316 - gfx::textW(b), 16, b, YELLOW);
  if (sv.lv[SANDY]) {
    bool ready = r.sandyCd <= 0 && r.sandyT <= 0;
    float f = r.sandyT > 0 ? r.sandyT / sandyDur() : 1.0f - fmaxf(0, r.sandyCd) / sandyCool();
    gfx::text(4, 153, ready ? "SANDY READY - CLICK" : "SANDY", ready ? CYAN : GREY);
    bar(4, 163, 80, 4, f, r.sandyT > 0 ? PINK : CYAN);
  }
  if (r.stopped) gfx::text(316 - gfx::textW("HOLDING"), 160, "HOLDING", GREY);
  for (int i = 0; i < NE; i++)
    if (en[i].on && en[i].type == 4) { bar(70, 24, 180, 4, en[i].hp / en[i].max, RED); break; }
  if (r.msgT > 0 && r.msg) gfx::textC(160, 33, r.msg, WHITE);
}

static void header(const char* title) {
  char b[24];
  gfx::clear(BG);
  gfx::rect(0, 0, gfx::W, 22, PANEL);
  gfx::rect(0, 22, gfx::W, 1, PINK);
  gfx::text(8, 4, title, YELLOW, 2);
  snprintf(b, sizeof(b), "$%lu", (unsigned long)sv.creds);
  gfx::text(312 - gfx::textW(b, 2), 4, b, YELLOW, 2);
}

static void drawMenu() {
  gfx::clear(BG);
  // skyline
  for (int i = 0; i < 20; i++) {
    int h = 30 + ((i * 37) % 53), x = i * 17 - 4;
    gfx::rect(x, 170 - h, 15, h, rgb(20,14,44));
    gfx::rect(x, 170 - h, 15, 1, (i & 1) ? rgb(110,30,90) : rgb(20,100,120));
    for (int y = 176 - h; y < 166; y += 8)
      if ((i * 7 + y) % 3 == 0) gfx::rect(x + 4, y, 6, 2, rgb(90,80,30));
  }
  int g = ((int)(uiTime * 10) % 23 == 0) ? 2 : 0;  // title glitch
  gfx::textC(160 - 1 - g, 10, "CHROME SWARM", PINK, 4);
  gfx::textC(160 + 1 + g, 11, "CHROME SWARM", CYAN, 4);
  gfx::textC(160, 10, "CHROME SWARM", YELLOW, 4);
  static const char* const IT[4] = {"JACK IN", "CHARACTER", "RIPPERDOC", "HOW TO PLAY"};
  for (int i = 0; i < 4; i++) {
    int y = 56 + i * 24;
    bool s = i == menuSel;
    gfx::rect(96, y, 128, 19, s ? YELLOW : PANEL);
    gfx::frame(96, y, 128, 19, s ? WHITE : DGREY);
    gfx::textC(160, y + 6, IT[i], s ? BLACK : CYAN);
  }
  for (int k = -1; k <= 1; k += 2)
    drawHero(160 + k * 90, 112, -1, k > 0, ((int)(uiTime * 3)) & 1);
}

static void drawStats() {
  char b[64];
  header("CHARACTER");
  gfx::frame(8, 30, 74, 106, PINK);
  // runner drawn 4x
  for (int j = 0; j < 11; j++)
    for (int i = 0; i < 10; i++) {
      char c = HERO_A[j][i];
      if (c == '.') continue;
      const char* k = strchr(KEYS, c);
      if (k && c) gfx::rect(25 + i * 4, 40 + j * 4, 4, 4, COLS[k - KEYS]);
    }
  gfx::textC(45, 92, "VEX", YELLOW, 2);
  int chrome = 0;
  for (int i = 0; i < NCW; i++) chrome += sv.lv[i];
  snprintf(b, sizeof(b), "CHROME %d", chrome);
  gfx::textC(45, 112, b, CYAN);
  snprintf(b, sizeof(b), "RUNS %lu", (unsigned long)sv.runs);
  gfx::textC(45, 123, b, GREY);

  const char* L[7] = {"MAX HP", "GUN DMG", "SPEED", "ARMOR", "DODGE", "RANGE", "REVIVE"};
  char V[7][10];
  snprintf(V[0], 10, "100");
  snprintf(V[1], 10, "%d", (int)(stGunDmg() + 0.5f));
  snprintf(V[2], 10, "%d", (int)(stSpeed() + 0.5f));
  snprintf(V[3], 10, "%d%%", (int)(stArmor() * 100 + 0.5f));
  snprintf(V[4], 10, "%d%%", (int)(stDodge() * 100 + 0.5f));
  snprintf(V[5], 10, "%d", (int)stRange());
  snprintf(V[6], 10, "%s", sv.lv[HEART] ? "YES" : "NO");
  for (int i = 0; i < 7; i++) {
    gfx::text(94, 32 + i * 13, L[i], GREY);
    gfx::text(146, 32 + i * 13, V[i], WHITE);
  }
  gfx::text(194, 32, "INSTALLED", PINK);
  int y = 44;
  for (int i = 0; i < NCW; i++)
    if (sv.lv[i]) {
      snprintf(b, sizeof(b), "%s %d", WARE[i].name, sv.lv[i]);
      gfx::text(194, y, b, CYAN);
      y += 11;
    }
  if (y == 44) gfx::text(194, y, "ALL MEAT. NO CHROME", GREY);
  gfx::rect(0, 143, gfx::W, 1, DGREY);
  timeStr(V[0], 10, sv.bestTime);
  snprintf(b, sizeof(b), "BEST %s   MOST KILLS %lu   WINS %lu", V[0], (unsigned long)sv.bestKills, (unsigned long)sv.wins);
  gfx::textC(160, 149, b, YELLOW);
  snprintf(b, sizeof(b), "LIFETIME KILLS %lu", (unsigned long)sv.kills);
  gfx::textC(160, 160, b, GREY);
}

static void drawShop() {
  char b[48];
  header("RIPPERDOC");
  int top = shopSel - 2;
  if (top > NCW - 5) top = NCW - 5;
  if (top < 0) top = 0;
  for (int row = 0; row < 5; row++) {
    int i = top + row, y = 27 + row * 22;
    bool s = i == shopSel, maxed = sv.lv[i] >= WARE[i].maxLv;
    gfx::rect(4, y, 312, 20, s ? PANEL : BG);
    if (s) gfx::frame(4, y, 312, 20, YELLOW);
    gfx::text(10, y + 6, WARE[i].name, s ? YELLOW : sv.lv[i] ? CYAN : GREY);
    for (int k = 0; k < WARE[i].maxLv; k++) gfx::rect(116 + k * 12, y + 6, 9, 7, k < sv.lv[i] ? PINK : DGREY);
    if (maxed) snprintf(b, sizeof(b), "MAXED");
    else snprintf(b, sizeof(b), "%s $%d", sv.lv[i] ? "UPGRADE" : "INSTALL", price(i));
    gfx::text(308 - gfx::textW(b), y + 6, b, maxed ? GREEN : sv.creds >= (uint32_t)price(i) ? WHITE : RED);
  }
  gfx::rect(0, 140, gfx::W, 1, DGREY);
  gfx::textC(160, 146, WARE[shopSel].desc, WHITE);
  gfx::textC(160, 159, "TURN: PICK  CLICK: BUY  SIDE: BACK", GREY);
}

static void drawHelp() {
  header("HOW TO PLAY");
  static const char* const L[] = {
    "TURN KNOB .... STEER YOUR RUNNER", "CLICK KNOB ... SANDEVISTAN", "TAP SIDE ..... STOP / GO",
    "HOLD SIDE .... PAUSE", "", "WEAPONS FIRE BY THEMSELVES.", "GRAB SHARDS TO LEVEL UP.",
    "SPEND $ ON CHROME AT THE RIPPERDOC.", "BEAT THE 3RD MECH TO WIN."};
  for (int i = 0; i < 9; i++) gfx::text(12, 30 + i * 13, L[i], i < 4 ? CYAN : WHITE);
  gfx::textC(160, 159, "CLICK TO GO BACK", GREY);
}

static void drawLevelUp() {
  char b[24];
  drawWorld();
  gfx::dim();
  gfx::textC(160, 12, "LEVEL UP", YELLOW, 3);
  for (int i = 0; i < nChoice; i++) {
    int y = 48 + i * 37, u = choice[i];
    bool s = i == pickSel;
    gfx::rect(40, y, 240, 32, s ? PANEL : BLACK);
    gfx::frame(40, y, 240, 32, s ? YELLOW : DGREY);
    if (s) gfx::frame(41, y + 1, 238, 30, YELLOW);
    gfx::text(50, y + 7, UP[u].name, s ? YELLOW : CYAN);
    gfx::text(50, y + 19, UP[u].desc, WHITE);
    if (u != U_HEAL) {
      if (r.up[u]) snprintf(b, sizeof(b), "LV %d", r.up[u] + 1);
      else snprintf(b, sizeof(b), "NEW");
      gfx::text(270 - gfx::textW(b), y + 7, b, PINK);
    }
  }
}

void gameDraw() {
  char b[64], t[10];
  switch (state) {
    case MENU: drawMenu(); break;
    case STATS: drawStats(); break;
    case SHOP: drawShop(); break;
    case HELP: drawHelp(); break;
    case PLAY: drawWorld(); drawHud(); break;
    case LEVELUP: drawLevelUp(); break;
    case PAUSE:
      drawWorld();
      gfx::dim();
      gfx::textC(160, 50, "PAUSED", YELLOW, 4);
      gfx::textC(160, 100, "CLICK KNOB: RESUME", CYAN);
      gfx::textC(160, 115, "TAP SIDE: QUIT RUN", PINK);
      break;
    case OVER:
      gfx::clear(BG);
      gfx::textC(160, 16, r.won ? "LEGEND" : "FLATLINED", r.won ? YELLOW : RED, 4);
      timeStr(t, sizeof(t), (int)r.t);
      snprintf(b, sizeof(b), "TIME %s   LEVEL %d", t, r.level);
      gfx::textC(160, 66, b, WHITE, 1);
      snprintf(b, sizeof(b), "KILLS %d", r.kills);
      gfx::textC(160, 82, b, PINK, 2);
      snprintf(b, sizeof(b), "+$%d", r.earned);
      gfx::textC(160, 108, b, YELLOW, 3);
      if (lockT <= 0) gfx::textC(160, 150, "CLICK TO CONTINUE", GREY);
      break;
  }
}
