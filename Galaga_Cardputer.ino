/*
 * ============================================================
 *  GALAGA-STYLE SHOOTER  for M5Stack Cardputer
 *  Board  : M5Stack Cardputer (ESP32-S3)
 *  Library: M5Cardputer / M5GFX
 * ============================================================
 *  k=LEFT  l=RIGHT  a=FIRE
 * ============================================================
 */

#include <M5Cardputer.h>
#include <M5GFX.h>
#include <math.h>

// ─── 画面定数 ────────────────────────────────────────────────
static const int SW = 240;
static const int SH = 135;
static const int STATUS_H = 14;
static const int PLAY_Y   = STATUS_H;

// ─── カラー ─────────────────────────────────────────────────
static const uint16_t C_BLACK   = 0x0000;
static const uint16_t C_WHITE   = 0xFFFF;
static const uint16_t C_GREEN   = 0x07E0;
static const uint16_t C_RED     = 0xF800;
static const uint16_t C_YELLOW  = 0xFFE0;
static const uint16_t C_CYAN    = 0x07FF;
static const uint16_t C_MAGENTA = 0xF81F;
static const uint16_t C_DKGRAY  = 0x2104;
static const uint16_t C_ORANGE  = 0xFC00;
static const uint16_t C_BLUE    = 0x001F;
static const uint16_t C_LTBLUE  = 0x3D9F;

// ─── ゲーム定数 ─────────────────────────────────────────────
static const int PLAYER_W   = 12;
static const int PLAYER_H   =  8;
static const int PLAYER_SPD =  3;
static const int MAX_LIVES  =  3;

// 敵
static const int ENEMY_COLS  =  8;
static const int ENEMY_ROWS  =  3;
static const int ENEMY_COUNT = ENEMY_COLS * ENEMY_ROWS;
static const int ENEMY_W     = 12;
static const int ENEMY_H     = 10;

// 弾
static const int MAX_PBULLETS = 2;
static const int MAX_EBULLETS = 6;
static const int PBULLET_SPD  = 6;
static const int EBULLET_SPD  = 3;

// ─── 敵タイプ ────────────────────────────────────────────────
// 0=蜂(Bee) 1=蝶(Butterfly) 2=ボスギャラガ
static const int TYPE_BEE  = 0;
static const int TYPE_BTF  = 1;
static const int TYPE_BOSS = 2;

// ─── 敵ステート ──────────────────────────────────────────────
enum EnemyState {
  ES_FORMATION,   // 編隊待機
  ES_ENTERING,    // 入場中（曲線移動）
  ES_DIVING,      // ダイブ攻撃中
  ES_RETURNING,   // 編隊に戻る
  ES_DEAD
};

// ─── ゲームステート ──────────────────────────────────────────
enum GameState { GS_TITLE, GS_ENTER, GS_PLAY, GS_STAGECLEAR, GS_OVER };

// ─── 構造体 ─────────────────────────────────────────────────
struct Bullet {
  float x, y, vx, vy;
  bool  active;
};

struct Enemy {
  float     x, y;          // 現在位置
  float     fx, fy;        // 編隊目標位置
  float     pathT;         // 入場/ダイブパス媒介変数 0.0~1.0
  float     pathX[4], pathY[4];  // ベジェ制御点
  EnemyState state;
  int       type;
  int       hp;            // ボスは2発
  bool      alive;
  int       enterDelay;    // 入場開始までの待機フレーム
};

// ─── グローバル変数 ──────────────────────────────────────────
static GameState   gState;
static M5GFX&      gfx    = M5Cardputer.Display;
static LGFX_Sprite sprite;

// Player
static float px, py;
static int   pLives;
static bool  pHit;
static int   pHitTimer;

// Bullets
static Bullet pBullets[MAX_PBULLETS];
static Bullet eBullets[MAX_EBULLETS];

// Enemies
static Enemy enemies[ENEMY_COUNT];
static int   aliveCount;
static int   inFormation;  // 編隊にいる敵数

// Stage
static int   gStage;
static int   gScore;
static int   gHiScore;

// タイマー
static uint32_t blinkTimer;
static bool     blinkOn;
static int      stageClearTimer;
static int      enterFrame;     // 入場演出フレームカウント

// ダイブ管理
static int   diveTimer;         // 次のダイブまでのフレーム
static int   diveInterval;      // ダイブ間隔

// BGM
static uint32_t bgmTimer;
static int      bgmStep;
static const int BGM_LEN = 8;
static const int BGM_NOTE[BGM_LEN] = {392,0,440,0,494,0,440,0};
static const int BGM_DUR = 100;

// 星フィールド
struct Star { int x, y, b; };
static const int STAR_COUNT = 30;
static Star stars[STAR_COUNT];

// ─── プロトタイプ ────────────────────────────────────────────
void initStars();
void updateStars();
void initStage();
void setupEnemyFormation();
void updatePlay();
void updateEnter();
void drawPlay();
void drawTitle();
void drawStageClear();
void drawGameOver();
void firePBullet();
void fireEBullet(int idx);
void startDive(int idx);
void cubicBezier(float t, float*px4, float*py4, float&ox, float&oy);
void drawEnemy(LGFX_Sprite&s, int x, int y, int type, int hp, uint16_t col);
void drawPlayer(LGFX_Sprite&s, int x, int y, uint16_t col);
void playSFX(int freq, int dur);
void updateBGM();

// ─── SETUP ───────────────────────────────────────────────────
void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.fillScreen(C_BLACK);
  sprite.createSprite(SW, SH);

  gHiScore   = 0;
  gStage     = 1;
  gState     = GS_TITLE;
  blinkTimer = 0;
  blinkOn    = true;
  initStars();
}

// ─── LOOP ────────────────────────────────────────────────────
void loop() {
  M5Cardputer.update();
  uint32_t now = millis();
  if (now - blinkTimer > 500) { blinkOn = !blinkOn; blinkTimer = now; }

  if (gState == GS_PLAY || gState == GS_ENTER) updateBGM();

  switch (gState) {
    case GS_TITLE:
      drawTitle();
      if (M5Cardputer.Keyboard.isKeyPressed(' ') ||
          M5Cardputer.Keyboard.isKeyPressed('a')) {
        delay(200);
        gStage = 1; gScore = 0;
        initStage();
        gState = GS_ENTER;
      }
      break;

    case GS_ENTER:
      updateEnter();
      drawPlay();
      break;

    case GS_PLAY:
      updatePlay();
      drawPlay();
      break;

    case GS_STAGECLEAR:
      stageClearTimer--;
      drawStageClear();
      if (stageClearTimer <= 0) {
        gStage++;
        initStage();
        gState = GS_ENTER;
      }
      break;

    case GS_OVER:
      drawGameOver();
      if (M5Cardputer.Keyboard.isKeyPressed(' ') ||
          M5Cardputer.Keyboard.isKeyPressed('a')) {
        delay(200);
        gState = GS_TITLE;
      }
      break;
  }
  delay(16);
}

// ─── 星フィールド ────────────────────────────────────────────
void initStars() {
  for (int i = 0; i < STAR_COUNT; i++) {
    stars[i].x = random(SW);
    stars[i].y = random(SH);
    stars[i].b = random(3);
  }
}

void updateStars() {
  for (int i = 0; i < STAR_COUNT; i++) {
    stars[i].y += stars[i].b + 1;
    if (stars[i].y >= SH) {
      stars[i].y = PLAY_Y;
      stars[i].x = random(SW);
    }
  }
}

// ─── ステージ初期化 ──────────────────────────────────────────
void initStage() {
  px     = SW / 2.0f - PLAYER_W / 2.0f;
  py     = SH - PLAYER_H - 4.0f;
  pLives = (gStage == 1) ? MAX_LIVES : pLives;  // ステージ継続時は残機そのまま
  pHit   = false;
  pHitTimer = 0;

  for (int i = 0; i < MAX_PBULLETS; i++) pBullets[i].active = false;
  for (int i = 0; i < MAX_EBULLETS; i++) eBullets[i].active = false;

  setupEnemyFormation();

  // ダイブ間隔: ステージが進むほど短く
  diveInterval = max(60, 180 - gStage * 15);
  diveTimer    = 90;
  enterFrame   = 0;

  bgmStep  = 0;
  bgmTimer = millis();
}

// ─── 編隊フォーメーション設定 ────────────────────────────────
void setupEnemyFormation() {
  // 編隊目標座標
  int startX = (SW - ENEMY_COLS * (ENEMY_W + 6)) / 2;
  int startY = PLAY_Y + 8;

  int idx = 0;
  for (int r = 0; r < ENEMY_ROWS; r++) {
    for (int c = 0; c < ENEMY_COLS; c++) {
      float fx = startX + c * (ENEMY_W + 6);
      float fy = startY + r * (ENEMY_H + 5);

      enemies[idx].fx    = fx;
      enemies[idx].fy    = fy;
      enemies[idx].alive = true;
      enemies[idx].state = ES_ENTERING;
      enemies[idx].enterDelay = idx * 4;  // 順番に入場

      // タイプ: 上段=BOSS, 中段=BTF, 下段=BEE
      if (r == 0 && (c == 3 || c == 4)) {
        enemies[idx].type = TYPE_BOSS;
        enemies[idx].hp   = 2;
      } else if (r == 1) {
        enemies[idx].type = TYPE_BTF;
        enemies[idx].hp   = 1;
      } else {
        enemies[idx].type = TYPE_BEE;
        enemies[idx].hp   = 1;
      }

      // 入場開始位置: 画面外から曲線で飛んでくる
      float startSide = (c < ENEMY_COLS / 2) ? -20.0f : (float)(SW + 20);
      enemies[idx].x = startSide;
      enemies[idx].y = -20.0f;

      // ベジェ制御点設定
      enemies[idx].pathX[0] = startSide;
      enemies[idx].pathY[0] = -20.0f;
      enemies[idx].pathX[1] = startSide + (c < ENEMY_COLS/2 ? 80 : -80);
      enemies[idx].pathY[1] = SH * 0.4f;
      enemies[idx].pathX[2] = fx + (c < ENEMY_COLS/2 ? 30 : -30);
      enemies[idx].pathY[2] = fy - 20;
      enemies[idx].pathX[3] = fx;
      enemies[idx].pathY[3] = fy;
      enemies[idx].pathT    = 0.0f;

      idx++;
    }
  }
  aliveCount  = ENEMY_COUNT;
  inFormation = 0;
}

// ─── ベジェ曲線補間 ──────────────────────────────────────────
void cubicBezier(float t, float* px4, float* py4, float& ox, float& oy) {
  float mt = 1.0f - t;
  ox = mt*mt*mt*px4[0] + 3*mt*mt*t*px4[1] + 3*mt*t*t*px4[2] + t*t*t*px4[3];
  oy = mt*mt*mt*py4[0] + 3*mt*mt*t*py4[1] + 3*mt*t*t*py4[2] + t*t*t*py4[3];
}

// ─── 入場演出更新 ────────────────────────────────────────────
void updateEnter() {
  updateStars();
  enterFrame++;
  bool allIn = true;

  for (int i = 0; i < ENEMY_COUNT; i++) {
    if (!enemies[i].alive) continue;
    if (enemies[i].state != ES_ENTERING) continue;

    if (enterFrame < enemies[i].enterDelay) { allIn = false; continue; }

    enemies[i].pathT += 0.025f;
    if (enemies[i].pathT >= 1.0f) {
      enemies[i].pathT = 1.0f;
      enemies[i].x     = enemies[i].fx;
      enemies[i].y     = enemies[i].fy;
      enemies[i].state = ES_FORMATION;
      inFormation++;
    } else {
      cubicBezier(enemies[i].pathT,
                  enemies[i].pathX, enemies[i].pathY,
                  enemies[i].x, enemies[i].y);
      allIn = false;
    }
  }

  if (allIn) {
    gState = GS_PLAY;
  }
}

// ─── プレイ更新 ──────────────────────────────────────────────
void updatePlay() {
  updateStars();

  // ── キー入力 ──────────────────────────────────────────────
  bool keyLeft  = M5Cardputer.Keyboard.isKeyPressed('k');
  bool keyRight = M5Cardputer.Keyboard.isKeyPressed('l');
  bool keyShot  = M5Cardputer.Keyboard.isKeyPressed('a');

  if (!pHit) {
    if (keyLeft)  { px -= PLAYER_SPD; if (px < 0) px = 0; }
    if (keyRight) { px += PLAYER_SPD; if (px > SW - PLAYER_W) px = SW - PLAYER_W; }
    static bool prevShot = false;
    if (keyShot && !prevShot) firePBullet();
    prevShot = keyShot;
  }

  if (pHit) { pHitTimer--; if (pHitTimer <= 0) pHit = false; }

  // ── プレイヤー弾 ─────────────────────────────────────────
  for (int i = 0; i < MAX_PBULLETS; i++) {
    if (!pBullets[i].active) continue;
    pBullets[i].y -= PBULLET_SPD;
    if (pBullets[i].y < PLAY_Y) pBullets[i].active = false;
  }

  // ── 編隊の左右揺れ ───────────────────────────────────────
  static float formOfs = 0;
  static float formDir = 0.4f;
  formOfs += formDir;
  if (formOfs > 8 || formOfs < -8) formDir = -formDir;

  // ── 敵更新 ───────────────────────────────────────────────
  for (int i = 0; i < ENEMY_COUNT; i++) {
    if (!enemies[i].alive) continue;

    if (enemies[i].state == ES_FORMATION) {
      // 編隊揺れ
      enemies[i].x = enemies[i].fx + formOfs;
      enemies[i].y = enemies[i].fy;
    }
    else if (enemies[i].state == ES_DIVING) {
      // ダイブ: ベジェ曲線で自機方向へ
      enemies[i].pathT += 0.018f + gStage * 0.002f;
      if (enemies[i].pathT >= 1.0f) {
        enemies[i].state = ES_RETURNING;
        enemies[i].pathT = 0.0f;
        // 戻りパス設定（画面下→上→編隊位置）
        enemies[i].pathX[0] = enemies[i].x;
        enemies[i].pathY[0] = enemies[i].y;
        enemies[i].pathX[1] = enemies[i].x + random(-60, 60);
        enemies[i].pathY[1] = SH + 40;
        enemies[i].pathX[2] = enemies[i].fx + random(-20, 20);
        enemies[i].pathY[2] = -30;
        enemies[i].pathX[3] = enemies[i].fx;
        enemies[i].pathY[3] = enemies[i].fy;
      } else {
        cubicBezier(enemies[i].pathT,
                    enemies[i].pathX, enemies[i].pathY,
                    enemies[i].x, enemies[i].y);
        // ダイブ中に弾を撃つ
        if (random(100) < 3) fireEBullet(i);
      }
    }
    else if (enemies[i].state == ES_RETURNING) {
      enemies[i].pathT += 0.02f;
      if (enemies[i].pathT >= 1.0f) {
        enemies[i].x     = enemies[i].fx;
        enemies[i].y     = enemies[i].fy;
        enemies[i].state = ES_FORMATION;
        inFormation++;
      } else {
        cubicBezier(enemies[i].pathT,
                    enemies[i].pathX, enemies[i].pathY,
                    enemies[i].x, enemies[i].y);
      }
    }
  }

  // ── ダイブ開始判定 ───────────────────────────────────────
  diveTimer--;
  if (diveTimer <= 0) {
    diveTimer = diveInterval;
    // 編隊にいる敵からランダムに選んでダイブ
    int attempts = 0;
    while (attempts < 30) {
      int idx = random(ENEMY_COUNT);
      if (enemies[idx].alive && enemies[idx].state == ES_FORMATION) {
        startDive(idx);
        inFormation--;
        break;
      }
      attempts++;
    }
  }

  // ── 敵弾移動 ─────────────────────────────────────────────
  for (int i = 0; i < MAX_EBULLETS; i++) {
    if (!eBullets[i].active) continue;
    eBullets[i].x += eBullets[i].vx;
    eBullets[i].y += eBullets[i].vy;
    if (eBullets[i].y > SH || eBullets[i].x < 0 || eBullets[i].x > SW)
      eBullets[i].active = false;
  }

  // ── 衝突: プレイヤー弾 vs 敵 ─────────────────────────────
  for (int b = 0; b < MAX_PBULLETS; b++) {
    if (!pBullets[b].active) continue;
    for (int i = 0; i < ENEMY_COUNT; i++) {
      if (!enemies[i].alive) continue;
      if (pBullets[b].x >= enemies[i].x &&
          pBullets[b].x <= enemies[i].x + ENEMY_W &&
          pBullets[b].y >= enemies[i].y &&
          pBullets[b].y <= enemies[i].y + ENEMY_H) {
        pBullets[b].active = false;
        enemies[i].hp--;
        if (enemies[i].hp <= 0) {
          enemies[i].alive = false;
          enemies[i].state = ES_DEAD;
          aliveCount--;
          if (enemies[i].type == TYPE_BOSS) gScore += 150;
          else if (enemies[i].type == TYPE_BTF) gScore += 80;
          else gScore += 50;
          playSFX(900, 50);
        } else {
          playSFX(600, 30);  // ボス1発目
        }
        break;
      }
    }
  }

  // ── 全滅チェック ─────────────────────────────────────────
  if (aliveCount <= 0) {
    if (gScore > gHiScore) gHiScore = gScore;
    stageClearTimer = 120;
    gState = GS_STAGECLEAR;
    playSFX(1047, 300);
    return;
  }

  // ── 衝突: 敵弾 vs プレイヤー ─────────────────────────────
  if (!pHit) {
    for (int i = 0; i < MAX_EBULLETS; i++) {
      if (!eBullets[i].active) continue;
      if (eBullets[i].x >= px && eBullets[i].x <= px + PLAYER_W &&
          eBullets[i].y >= py && eBullets[i].y <= py + PLAYER_H) {
        eBullets[i].active = false;
        pLives--;
        pHit      = true;
        pHitTimer = 60;
        playSFX(150, 400);
        if (pLives <= 0) {
          if (gScore > gHiScore) gHiScore = gScore;
          gState = GS_OVER;
          return;
        }
      }
    }
  }

  // ── 衝突: ダイブ敵 vs プレイヤー ─────────────────────────
  if (!pHit) {
    for (int i = 0; i < ENEMY_COUNT; i++) {
      if (!enemies[i].alive) continue;
      if (enemies[i].state != ES_DIVING) continue;
      if (enemies[i].x + 2 >= px && enemies[i].x <= px + PLAYER_W &&
          enemies[i].y + 2 >= py && enemies[i].y <= py + PLAYER_H) {
        enemies[i].alive = false;
        enemies[i].state = ES_DEAD;
        aliveCount--;
        pLives--;
        pHit      = true;
        pHitTimer = 60;
        playSFX(150, 400);
        if (pLives <= 0) {
          if (gScore > gHiScore) gHiScore = gScore;
          gState = GS_OVER;
          return;
        }
      }
    }
  }
}

// ─── ダイブ開始 ──────────────────────────────────────────────
void startDive(int idx) {
  enemies[idx].state  = ES_DIVING;
  enemies[idx].pathT  = 0.0f;

  float sx = enemies[idx].x;
  float sy = enemies[idx].y;
  float tx = px + PLAYER_W / 2.0f;
  float ty = py;

  // ベジェ制御点: 自機方向に向かう曲線
  enemies[idx].pathX[0] = sx;
  enemies[idx].pathY[0] = sy;
  enemies[idx].pathX[1] = sx + random(-40, 40);
  enemies[idx].pathY[1] = sy + (ty - sy) * 0.3f;
  enemies[idx].pathX[2] = tx + random(-30, 30);
  enemies[idx].pathY[2] = ty - 20;
  enemies[idx].pathX[3] = tx;
  enemies[idx].pathY[3] = SH + 20;  // 画面外へ抜ける
}

// ─── プレイヤー弾発射 ────────────────────────────────────────
void firePBullet() {
  for (int i = 0; i < MAX_PBULLETS; i++) {
    if (!pBullets[i].active) {
      pBullets[i].x      = px + PLAYER_W / 2.0f - 1;
      pBullets[i].y      = py - 5;
      pBullets[i].vx     = 0;
      pBullets[i].vy     = -PBULLET_SPD;
      pBullets[i].active = true;
      playSFX(1400, 30);
      return;
    }
  }
}

// ─── 敵弾発射 ────────────────────────────────────────────────
void fireEBullet(int idx) {
  for (int i = 0; i < MAX_EBULLETS; i++) {
    if (!eBullets[i].active) {
      float ex = enemies[idx].x + ENEMY_W / 2.0f;
      float ey = enemies[idx].y + ENEMY_H;
      float dx = (px + PLAYER_W / 2.0f) - ex;
      float dy = py - ey;
      float len = sqrtf(dx*dx + dy*dy);
      if (len < 1) len = 1;
      eBullets[i].x      = ex;
      eBullets[i].y      = ey;
      eBullets[i].vx     = dx / len * EBULLET_SPD;
      eBullets[i].vy     = dy / len * EBULLET_SPD;
      eBullets[i].active = true;
      return;
    }
  }
}

// ─── BGM ─────────────────────────────────────────────────────
void updateBGM() {
  uint32_t now = millis();
  if (now - bgmTimer > (uint32_t)BGM_DUR) {
    bgmTimer = now;
    int freq = BGM_NOTE[bgmStep % BGM_LEN];
    if (freq > 0) M5Cardputer.Speaker.tone(freq, BGM_DUR - 10);
    bgmStep++;
  }
}

void playSFX(int freq, int dur) {
  M5Cardputer.Speaker.tone(freq, dur);
}

// ─── 描画: プレイ画面 ────────────────────────────────────────
void drawPlay() {
  sprite.fillScreen(C_BLACK);

  // 星
  for (int i = 0; i < STAR_COUNT; i++) {
    uint16_t sc = (stars[i].b == 0) ? C_DKGRAY :
                  (stars[i].b == 1) ? 0x8410 : C_WHITE;
    sprite.drawPixel(stars[i].x, stars[i].y, sc);
  }

  // ステータスバー
  sprite.fillRect(0, 0, SW, STATUS_H, C_DKGRAY);
  sprite.setTextSize(1);
  sprite.setTextColor(C_WHITE);
  sprite.setCursor(2, 3);
  sprite.printf("SCORE:%05d", gScore);
  sprite.setCursor(88, 3);
  sprite.printf("HI:%05d", gHiScore);
  sprite.setCursor(168, 3);
  sprite.printf("STG:%d", gStage);
  sprite.setCursor(196, 3);
  sprite.print("L:");
  for (int i = 0; i < pLives; i++) drawPlayer(sprite, 212 + i * 9, 2, C_GREEN);
  sprite.drawFastHLine(0, STATUS_H, SW, C_DKGRAY);

  // 敵
  for (int i = 0; i < ENEMY_COUNT; i++) {
    if (!enemies[i].alive) continue;
    uint16_t col;
    if (enemies[i].type == TYPE_BOSS)
      col = (enemies[i].hp == 2) ? C_CYAN : C_LTBLUE;
    else if (enemies[i].type == TYPE_BTF) col = C_MAGENTA;
    else col = C_GREEN;
    drawEnemy(sprite, (int)enemies[i].x, (int)enemies[i].y,
              enemies[i].type, enemies[i].hp, col);
  }

  // プレイヤー弾
  for (int i = 0; i < MAX_PBULLETS; i++) {
    if (!pBullets[i].active) continue;
    sprite.fillRect((int)pBullets[i].x, (int)pBullets[i].y, 2, 6, C_YELLOW);
  }

  // 敵弾
  for (int i = 0; i < MAX_EBULLETS; i++) {
    if (!eBullets[i].active) continue;
    sprite.fillCircle((int)eBullets[i].x, (int)eBullets[i].y, 2, C_ORANGE);
  }

  // プレイヤー
  if (!(pHit && (pHitTimer % 6 < 3))) {
    drawPlayer(sprite, (int)px, (int)py, C_GREEN);
  }

  sprite.pushSprite(&M5Cardputer.Display, 0, 0);
}

// ─── 描画: タイトル ──────────────────────────────────────────
void drawTitle() {
  sprite.fillScreen(C_BLACK);

  // 星
  for (int i = 0; i < STAR_COUNT; i++) {
    sprite.drawPixel(stars[i].x, stars[i].y, C_WHITE);
  }

  sprite.setTextSize(2);
  sprite.setTextColor(C_YELLOW);
  sprite.setCursor(52, 12);
  sprite.print("G A L A G A");

  // デモ敵表示
  drawEnemy(sprite, 30,  48, TYPE_BOSS, 2, C_CYAN);
  drawEnemy(sprite, 70,  48, TYPE_BOSS, 1, C_LTBLUE);
  drawEnemy(sprite, 110, 48, TYPE_BTF,  1, C_MAGENTA);
  drawEnemy(sprite, 150, 48, TYPE_BEE,  1, C_GREEN);
  drawEnemy(sprite, 190, 48, TYPE_BEE,  1, C_GREEN);

  if (blinkOn) {
    sprite.setTextSize(1);
    sprite.setTextColor(C_WHITE);
    sprite.setCursor(58, 75);
    sprite.print("PRESS a TO START");
  }

  sprite.setTextSize(1);
  sprite.setTextColor(C_DKGRAY);
  sprite.setCursor(68, 92);
  sprite.printf("HI-SCORE: %05d", gHiScore);

  sprite.setTextColor(C_DKGRAY);
  sprite.setCursor(30, 108);
  sprite.print("k=LEFT  l=RIGHT  a=FIRE");

  // スコア表
  sprite.setTextColor(C_CYAN);    sprite.setCursor(10, 122); sprite.print("BOSS=150");
  sprite.setTextColor(C_MAGENTA); sprite.setCursor(80, 122); sprite.print("BTF=80");
  sprite.setTextColor(C_GREEN);   sprite.setCursor(148, 122); sprite.print("BEE=50");

  sprite.pushSprite(&M5Cardputer.Display, 0, 0);
}

// ─── 描画: ステージクリア ────────────────────────────────────
void drawStageClear() {
  sprite.fillScreen(C_BLACK);
  for (int i = 0; i < STAR_COUNT; i++)
    sprite.drawPixel(stars[i].x, stars[i].y, C_WHITE);

  sprite.setTextSize(2);
  sprite.setTextColor(C_YELLOW);
  sprite.setCursor(30, 25);
  sprite.printf("STAGE %d CLEAR!", gStage);

  sprite.setTextSize(1);
  sprite.setTextColor(C_WHITE);
  sprite.setCursor(60, 62);
  sprite.printf("SCORE: %05d", gScore);

  sprite.setTextColor(C_CYAN);
  sprite.setCursor(45, 82);
  sprite.printf("NEXT: STAGE %d", gStage + 1);

  // 花火
  for (int i = 0; i < 15; i++) {
    int fx = (i * 41 + millis() / 80)  % SW;
    int fy = (i * 31 + millis() / 100) % (SH / 2) + 20;
    uint16_t cc = (i%4==0)?C_YELLOW:(i%4==1)?C_CYAN:(i%4==2)?C_MAGENTA:C_GREEN;
    sprite.fillCircle(fx, fy, 2, cc);
  }

  sprite.pushSprite(&M5Cardputer.Display, 0, 0);
}

// ─── 描画: ゲームオーバー ────────────────────────────────────
void drawGameOver() {
  sprite.fillScreen(C_BLACK);
  for (int i = 0; i < STAR_COUNT; i++)
    sprite.drawPixel(stars[i].x, stars[i].y, C_WHITE);

  sprite.setTextSize(2);
  sprite.setTextColor(C_RED);
  sprite.setCursor(44, 25);
  sprite.print("GAME OVER");

  sprite.setTextSize(1);
  sprite.setTextColor(C_WHITE);
  sprite.setCursor(60, 60);
  sprite.printf("SCORE: %05d", gScore);
  sprite.setCursor(60, 76);
  sprite.printf("BEST:  %05d", gHiScore);
  sprite.setCursor(60, 92);
  sprite.printf("STAGE: %d", gStage);

  if (blinkOn) {
    sprite.setTextColor(C_YELLOW);
    sprite.setCursor(52, 112);
    sprite.print("PRESS a TO RETRY");
  }
  sprite.pushSprite(&M5Cardputer.Display, 0, 0);
}

// ─── 敵キャラ描画 ────────────────────────────────────────────
void drawEnemy(LGFX_Sprite& s, int x, int y, int type, int hp, uint16_t col) {
  if (type == TYPE_BEE) {
    // 蜂型: 縦長の虫
    s.fillRect(x+4, y,   4, 2, col);
    s.fillRect(x+2, y+2, 8, 2, col);
    s.fillRect(x,   y+4, 12,2, col);
    s.fillRect(x+2, y+6, 8, 2, col);
    s.fillRect(x+4, y+8, 4, 2, col);
    // 目
    s.drawPixel(x+3, y+4, C_RED);
    s.drawPixel(x+8, y+4, C_RED);
  } else if (type == TYPE_BTF) {
    // 蝶型: 翼が広い
    s.fillRect(x+3, y,   6, 2, col);
    s.fillRect(x,   y+2, 12,4, col);
    s.fillRect(x+1, y+6, 10,2, col);
    s.fillRect(x+3, y+8, 6, 2, col);
    // 翼の模様
    s.drawPixel(x+1, y+3, C_WHITE);
    s.drawPixel(x+10,y+3, C_WHITE);
  } else {
    // ボスギャラガ: 大きめ (12x10)
    uint16_t wing = (hp == 2) ? C_YELLOW : C_ORANGE;
    s.fillRect(x+3, y,   6, 2, col);
    s.fillRect(x+1, y+2, 10,2, col);
    s.fillRect(x,   y+4, 12,2, col);
    s.fillRect(x+1, y+6, 10,2, col);
    s.fillRect(x+2, y+8, 8, 2, col);
    // 翼ハイライト
    s.drawPixel(x+1, y+4, wing);
    s.drawPixel(x+10,y+4, wing);
    s.drawPixel(x+2, y+2, wing);
    s.drawPixel(x+9, y+2, wing);
  }
}

// ─── プレイヤー描画 ──────────────────────────────────────────
void drawPlayer(LGFX_Sprite& s, int x, int y, uint16_t col) {
  s.fillRect(x+5, y,   2, 2, col);
  s.fillRect(x+4, y+2, 4, 2, col);
  s.fillRect(x+3, y+4, 6, 2, col);
  s.fillRect(x,   y+6, 12,2, col);
}
