// ============================================================================
//  植物大战僵尸 · C++ 3D 迷你版
//  ---------------------------------------------------------------------------
//  单文件 Win32 + GDI+ 程序，把网页版的全部玩法与 3D 画面完整移植到 C++。
//  编译（Visual Studio 2022/2026 的开发者命令提示符）：
//      cl /utf-8 /EHsc /O2 pvz_3d.cpp /Fe:pvz_3d.exe /link gdiplus.lib
//  运行：直接双击 pvz_3d.exe。
//
//  玩法与规则（与网页版完全一致）：
//   - 5 行 x 9 列透视草地，越远的行越小（真 3D 投影 + 反向映射点击）。
//   - 5 种植物：向日葵(50)、豌豆射手(100)、坚果墙(50)、寒冰豌豆(175)、土豆地雷(25)。
//   - 2 种僵尸：普通(120 血)、路障(180 血，击退 8 只普通后出现)。
//   - 向日葵种下 3~12.5 秒首次产阳光，之后每轮 23.5~25 秒产 25 阳光。
//   - 土豆地雷埋 12 秒后出土，踩到爆炸造成 200 伤害（一击秒杀路障）。
//   - 种下 3 株向日葵且拥有 25 阳光后第一只僵尸才出现。
//   - 击退 10 只前每条路最多 1 只、场上最多 2 只；之后解锁同行多只与总数不限。
//   - 击退 100 只获胜；僵尸走到最左侧失败。
// ============================================================================

#define NOMINMAX          // 禁用 windows.h 的 min/max 宏，避免与 std::min/std::max 冲突
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>      // GET_X_LPARAM / GET_Y_LPARAM
#include <gdiplus.h>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <vector>
#include <string>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")

using namespace Gdiplus;

// ---------------------------- 颜色与数学小工具 ----------------------------
static inline int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

// 把颜色亮度乘以系数 f，用于生成受光面 / 背光面
static Color shade(Color c, float f) {
    return Color(c.GetA(),
                 clamp255((int)(c.GetR() * f)),
                 clamp255((int)(c.GetG() * f)),
                 clamp255((int)(c.GetB() * f)));
}
static Color C(int r, int g, int b)          { return Color(255, r, g, b); }
static Color CA(int a, int r, int g, int b)  { return Color(a, r, g, b); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

// 均匀随机实数 [a, b)
static double randRange(double a, double b) {
    return a + (double)rand() / RAND_MAX * (b - a);
}

// ============================== 游戏规则常量 ==============================
const int    ROWS = 5;                  // 行数（0 为最靠近玩家的一行）
const int    COLS = 9;                  // 列数
const int    W = 960, H = 560;          // 画布尺寸
const int    TOP = 60;                  // 顶部信息栏高度

// 透视草地：近端宽、远端窄，形成 3D 纵深感
const float  NEAR_LEFT = 80, NEAR_RIGHT = 880, NEAR_Y = 520;
const float  FAR_LEFT  = 240, FAR_RIGHT = 720, FAR_Y  = 150;
const float  HOUSE_NEAR_LEFT = 10, HOUSE_FAR_LEFT = 170;

const int    WIN_KILLS            = 100;   // 胜利所需击退数
const double SKY_SUN_INTERVAL     = 15;    // 天降阳光间隔（秒）
const int    SUNFLOWERS_TO_START  = 3;     // 种 3 株向日葵且阳光 >=25 才出僵尸
const double POTATO_ARM_TIME      = 12;    // 土豆地雷出土时间（秒）
const double POTATO_MINE_DAMAGE   = 200;   // 爆炸伤害（秒杀 180 血路障）
const int    CONE_TRIGGER         = 8;     // 击退 8 只普通僵尸后路障出现
const int    MULTI_ZOMBIE_UNLOCK  = 10;    // 击退 10 只后同行可多只、总数不限
const int    MAX_ALIVE_ZOMBIES    = 2;     // 解锁前场上同时最多 2 只
const double NORMAL_HP            = 120;   // 普通僵尸血量
const double CONE_HP              = 180;   // 路障僵尸血量（1.5 倍）
const double BULLET_DAMAGE        = 20;    // 子弹伤害
const double SHOOT_INTERVAL       = 1.25 / 0.75; // 射击间隔（频率降为 75%）
const double ICE_SLOW_DURATION    = 2.5;   // 寒冰减速持续（秒）
const double ICE_SLOW_FACTOR      = 0.5;   // 减速期间速度减半
const double BULLET_SPEED         = 5.5;   // 子弹速度（格/秒）

// 植物类型
enum PlantType { PT_SUN, PT_PEA, PT_NUT, PT_ICE, PT_POTATO };

// 卡片区域（与网页版一致）
struct Card { float x, y, w, h; const wchar_t* label; int cost; const wchar_t* desc; };
static Card cards[5] = {
    { 96,  8, 144, 44, L"向日葵",     50,  L"产阳光" },
    { 246, 8, 144, 44, L"豌豆射手",   100, L"打僵尸" },
    { 396, 8, 144, 44, L"坚果墙",     50,  L"抗啃咬" },
    { 546, 8, 144, 44, L"寒冰豌豆",   175, L"减速僵尸" },
    { 696, 8, 144, 44, L"土豆地雷",   25,  L"12秒出土·秒杀" }
};
static const Card pauseBtn = { 856, 8, 88, 44, L"暂停", 0, L"" };
static const Card startBtn = { 380, 340, 200, 56, L"开始游戏", 0, L"" };

static bool inRect(float x, float y, const Card& r) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

// ============================== 实体数据结构 ==============================
struct Plant {
    PlantType type;
    double hp, maxHp;
    double timer;        // 向日葵产阳光 / 射手开火的计时器
    double sunInterval;  // 向日葵当前这一轮的产出间隔
    bool   armed;        // 土豆地雷是否已出土
    double armTimer;     // 土豆地雷埋藏计时
};
struct Bullet { int row; double gx; bool ice; };
struct Zombie {
    int row; double gx; bool cone;
    double hp, maxHp, speed, attackTimer, slowTimer;
};
struct Sun {
    double x, y, targetY, life, alpha;
    int value;
};
struct Floater { std::wstring text; double x, y, life; Color color; };
struct Boom { double x, y, life, scale; };
struct Proj { float x, y, scale; };   // 世界坐标投影到屏幕的结果

// ============================== 透视投影 ==================================
// t=0 最近，t=1 最远
static void rowBounds(float t, float& left, float& right, float& y, float& scale) {
    left  = lerpf(NEAR_LEFT,  FAR_LEFT,  t);
    right = lerpf(NEAR_RIGHT, FAR_RIGHT, t);
    y     = lerpf(NEAR_Y,     FAR_Y,     t);
    scale = lerpf(1.05f,      0.55f,     t);
}

// 世界坐标 (行 row, 列坐标 gx，单位：格) -> 屏幕坐标
static Proj worldToScreen(int row, double gx) {
    float t = (row + 0.5f) / ROWS;
    float left, right, y, scale;
    rowBounds(t, left, right, y, scale);
    Proj p;
    p.x = lerpf(left, right, (float)(gx / COLS));
    p.y = y;
    p.scale = scale;
    return p;
}

// 屏幕坐标 -> 草地格子（点击用）
static bool screenToCell(float sx, float sy, int& row, int& col) {
    float t = (NEAR_Y - sy) / (NEAR_Y - FAR_Y);
    if (t < 0 || t > 1) return false;
    row = std::min(ROWS - 1, (int)(t * ROWS));
    float left, right, y, scale;
    rowBounds(t, left, right, y, scale);
    float gx = (sx - left) / (right - left) * COLS;
    if (gx < 0 || gx >= COLS) return false;
    col = std::min(COLS - 1, (int)gx);
    return true;
}

// 某个格子的四个角（画透视四边形用）
struct Quad { PointF nl, nr, fl, fr; };
static Quad cellQuad(int r, int c) {
    float t0 = (float)r / ROWS, t1 = (float)(r + 1) / ROWS;
    float nl, nr, ny, ns, fl, fr, fy, fs;
    rowBounds(t0, nl, nr, ny, ns);
    rowBounds(t1, fl, fr, fy, fs);
    Quad q;
    q.nl = PointF(lerpf(nl, nr, (float)c / COLS), ny);
    q.nr = PointF(lerpf(nl, nr, (float)(c + 1) / COLS), ny);
    q.fl = PointF(lerpf(fl, fr, (float)c / COLS), fy);
    q.fr = PointF(lerpf(fl, fr, (float)(c + 1) / COLS), fy);
    return q;
}

// ============================== 全局游戏状态 ==============================
enum GameState { ST_START, ST_PLAYING, ST_PAUSED, ST_OVER };

static GameState g_state   = ST_START;
static bool      g_win     = false;
static double    g_sun     = 50;
static int       g_kills   = 0;
static int       g_normalKills = 0;
static double    g_elapsed = 0;
static PlantType g_selected = PT_SUN;
static int       g_sunflowersPlanted = 0;
static bool      g_zombieStarted = false;

static Plant*    g_plants[ROWS][COLS];
static std::vector<Bullet>   g_bullets;
static std::vector<Zombie>   g_zombies;
static std::vector<Sun>      g_suns;
static std::vector<Floater>  g_floaters;
static std::vector<Boom>     g_booms;
static double    g_waveTimer = 0;
static double    g_skySunTimer = 0;
static float     g_mouseX = -1, g_mouseY = -1;

static void addFloater(const wchar_t* text, double x, double y, Color col) {
    Floater f;
    f.text = text; f.x = x; f.y = y; f.life = 1.1; f.color = col;
    g_floaters.push_back(f);
}

static void resetGame() {
    g_sun = 50;
    g_kills = 0;
    g_normalKills = 0;
    g_elapsed = 0;
    g_selected = PT_SUN;
    g_sunflowersPlanted = 0;
    g_zombieStarted = false;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            g_plants[r][c] = nullptr;
    g_bullets.clear(); g_zombies.clear(); g_suns.clear();
    g_floaters.clear(); g_booms.clear();
    g_waveTimer = 0;
    g_skySunTimer = 5;   // 天降阳光首次约在第 10 秒（5 + 15）
}

// ============================== 生成逻辑 ==================================
static void spawnZombie() {
    // 击退 10 只前场上最多 2 只；解锁后总数不再受限
    if (g_kills < MULTI_ZOMBIE_UNLOCK && (int)g_zombies.size() >= MAX_ALIVE_ZOMBIES) return;

    int row;
    if (g_kills < MULTI_ZOMBIE_UNLOCK) {
        // 前期每条路同时最多 1 只，只挑空行
        bool occupied[ROWS] = { false };
        for (const Zombie& z : g_zombies) occupied[z.row] = true;
        std::vector<int> freeRows;
        for (int r = 0; r < ROWS; r++) if (!occupied[r]) freeRows.push_back(r);
        if (freeRows.empty()) return;
        row = freeRows[rand() % freeRows.size()];
    } else {
        // 解锁后同一行可以有多只
        row = rand() % ROWS;
    }

    bool cone = (g_normalKills >= CONE_TRIGGER) && (randRange(0, 1) < 0.4);
    Zombie z;
    z.row = row;
    z.gx = COLS + 0.4;                       // 从右侧场外进入
    z.cone = cone;
    z.hp = z.maxHp = cone ? CONE_HP : NORMAL_HP;
    z.speed = 0.20 + randRange(0, 0.08);     // 格/秒
    z.attackTimer = 0;
    z.slowTimer = 0;
    g_zombies.push_back(z);
}

static void spawnSun(double x, double targetY) {
    Sun s;
    s.x = x; s.y = FAR_Y - 20; s.targetY = targetY;
    s.value = 25; s.life = 9; s.alpha = 1;
    g_suns.push_back(s);
}

static void plantAt(int r, int c) {
    Proj pos = worldToScreen(r, c + 0.5);
    if (g_plants[r][c]) {
        addFloater(L"这里已有植物", pos.x, pos.y - 20 * pos.scale, C(255, 179, 179));
        return;
    }
    int cost = cards[g_selected].cost;
    if (g_sun < cost) {
        addFloater(L"阳光不足", pos.x, pos.y - 20 * pos.scale, C(255, 179, 179));
        return;
    }
    g_sun -= cost;
    Plant* p = new Plant();
    p->type = g_selected;
    p->maxHp = (g_selected == PT_NUT) ? 400 : (g_selected == PT_SUN ? 60 : 100);
    p->hp = p->maxHp;
    p->timer = 0;
    // 向日葵：首次 3~12.5 秒，之后每轮 23.5~25 秒（平均约 24 秒）
    if (g_selected == PT_SUN) {
        p->sunInterval = randRange(3, 12.5);
        g_sunflowersPlanted++;
    }
    // 土豆地雷：埋 12 秒后才 armed，期间不会爆炸也不会被啃
    if (g_selected == PT_POTATO) {
        p->armed = false;
        p->armTimer = 0;
    }
    g_plants[r][c] = p;
    addFloater(L"- 25", pos.x, pos.y - 30 * pos.scale, C(255, 227, 110));
}

// ============================== 每帧更新 ==================================
static void endGame(bool win) {
    g_state = ST_OVER;
    g_win = win;
}

static void update(double dt) {
    g_elapsed += dt;

    // 天降阳光：落点落在随机格子上
    g_skySunTimer += dt;
    if (g_skySunTimer >= SKY_SUN_INTERVAL) {
        g_skySunTimer -= SKY_SUN_INTERVAL;
        int r = rand() % ROWS;
        double gx = randRange(0, COLS);
        Proj pos = worldToScreen(r, gx);
        spawnSun(pos.x, pos.y);
    }

    // 阳光下落与消失
    for (int i = (int)g_suns.size() - 1; i >= 0; i--) {
        Sun& s = g_suns[i];
        if (s.y < s.targetY) s.y = std::min(s.targetY, s.y + 95 * dt);
        else {
            s.life -= dt;
            if (s.life < 2) s.alpha = std::max(0.0, s.life / 2);
            if (s.life <= 0) g_suns.erase(g_suns.begin() + i);
        }
    }

    // 提示文字与爆炸特效计时
    for (int i = (int)g_floaters.size() - 1; i >= 0; i--) {
        g_floaters[i].life -= dt;
        g_floaters[i].y -= 30 * dt;
        if (g_floaters[i].life <= 0) g_floaters.erase(g_floaters.begin() + i);
    }
    for (int i = (int)g_booms.size() - 1; i >= 0; i--) {
        g_booms[i].life -= dt;
        if (g_booms[i].life <= 0) g_booms.erase(g_booms.begin() + i);
    }

    // 植物行为
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            Plant* p = g_plants[r][c];
            if (!p) continue;
            Proj pos = worldToScreen(r, c + 0.5);

            if (p->type == PT_SUN) {
                p->timer += dt;
                if (p->timer >= p->sunInterval) {
                    p->timer -= p->sunInterval;
                    p->sunInterval = randRange(23.5, 25.0);
                    spawnSun(pos.x, pos.y);
                }
            } else if (p->type == PT_PEA || p->type == PT_ICE) {
                // 只有同一行右侧存在僵尸时才开火
                bool hasTarget = false;
                for (const Zombie& z : g_zombies)
                    if (z.hp > 0 && z.row == r && z.gx > c) { hasTarget = true; break; }
                if (hasTarget) {
                    p->timer += dt;
                    if (p->timer >= SHOOT_INTERVAL) {
                        p->timer -= SHOOT_INTERVAL;
                        Bullet b;
                        b.row = r; b.gx = c + 0.35; b.ice = (p->type == PT_ICE);
                        g_bullets.push_back(b);
                    }
                } else {
                    p->timer = std::min(p->timer, SHOOT_INTERVAL);
                }
            } else if (p->type == PT_POTATO) {
                if (!p->armed) {
                    p->armTimer += dt;
                    if (p->armTimer >= POTATO_ARM_TIME) {
                        p->armed = true;
                        addFloater(L"地雷就绪！", pos.x, pos.y - 30 * pos.scale, C(255, 213, 79));
                    }
                } else {
                    // 已出土：同格僵尸踩到就爆炸
                    Zombie* victim = nullptr;
                    for (Zombie& z : g_zombies)
                        if (z.hp > 0 && z.row == r && z.gx >= c - 0.1 && z.gx <= c + 0.9) {
                            victim = &z; break;
                        }
                    if (victim) {
                        victim->hp -= POTATO_MINE_DAMAGE;
                        delete g_plants[r][c];
                        g_plants[r][c] = nullptr;
                        Boom b;
                        b.x = pos.x; b.y = pos.y - 8 * pos.scale; b.life = 0.5; b.scale = pos.scale;
                        g_booms.push_back(b);
                        addFloater(L"轰！", pos.x, pos.y - 40 * pos.scale, C(255, 152, 0));
                    }
                }
            }
        }
    }

    // 子弹移动与命中（单位：格）
    for (int i = (int)g_bullets.size() - 1; i >= 0; i--) {
        Bullet& b = g_bullets[i];
        double prev = b.gx;
        b.gx += BULLET_SPEED * dt;
        bool hit = false;
        for (Zombie& z : g_zombies) {
            if (z.hp <= 0 || z.row != b.row) continue;
            if (prev <= z.gx + 0.15 && b.gx >= z.gx - 0.2) {
                z.hp -= BULLET_DAMAGE;
                if (b.ice) z.slowTimer = ICE_SLOW_DURATION;
                hit = true;
                break;
            }
        }
        if (hit || b.gx > COLS + 1) g_bullets.erase(g_bullets.begin() + i);
    }

    // 死亡僵尸计数
    for (int i = (int)g_zombies.size() - 1; i >= 0; i--) {
        if (g_zombies[i].hp <= 0) {
            Zombie dead = g_zombies[i];
            g_kills++;
            if (!dead.cone) g_normalKills++;
            Proj pos = worldToScreen(dead.row, dead.gx);
            if (dead.cone)
                addFloater(L"击退路障 +1", pos.x, pos.y - 25 * pos.scale, C(255, 183, 77));
            else
                addFloater(L"击退 +1", pos.x, pos.y - 25 * pos.scale, C(182, 255, 138));
            g_zombies.erase(g_zombies.begin() + i);
        }
    }

    // 生成僵尸：种够 3 株向日葵且当前阳光 >= 25 才解锁
    if (!g_zombieStarted && g_sunflowersPlanted >= SUNFLOWERS_TO_START && g_sun >= 25) {
        g_zombieStarted = true;
        g_waveTimer = 0;
    }
    if (g_zombieStarted) {
        g_waveTimer += dt;
        double interval = std::max(3.0, 5.5 - g_kills * 0.025);
        if (g_waveTimer >= interval) {
            g_waveTimer -= interval;
            spawnZombie();
        }
    }

    // 僵尸移动 / 啃植物 / 减速
    for (Zombie& z : g_zombies) {
        if (z.slowTimer > 0) z.slowTimer -= dt;
        double factor = (z.slowTimer > 0) ? ICE_SLOW_FACTOR : 1.0;
        int c = (int)z.gx;
        Plant* target = nullptr;
        if (c >= 0 && c < COLS) {
            Plant* candidate = g_plants[z.row][c];
            // 土豆地雷埋着啃不到；出土后走爆炸逻辑，也不算普通啃食目标
            if (candidate && candidate->type != PT_POTATO) target = candidate;
        }
        if (target && z.gx <= c + 0.75) {
            z.attackTimer -= dt;
            if (z.attackTimer <= 0) {
                z.attackTimer = 0.55;
                target->hp -= 12;
                if (target->hp <= 0) {
                    delete g_plants[z.row][c];
                    g_plants[z.row][c] = nullptr;
                }
            }
        } else {
            z.gx -= z.speed * factor * dt;
        }
    }

    // 胜负判定
    for (const Zombie& z : g_zombies) {
        if (z.gx < 0) { endGame(false); return; }
    }
    if (g_kills >= WIN_KILLS && g_zombies.empty()) endGame(true);
}

// ============================================================================
//                           3D 立体绘制辅助
// ============================================================================

// 带光照的球体：径向渐变做明暗面，再叠高光点
static void ball3D(Graphics& g, float x, float y, float rx, float ry,
                   Color light, Color dark, float gloss) {
    if (rx <= 0 || ry <= 0) return;
    GraphicsPath path;
    path.AddEllipse(x - rx, y - ry, 2 * rx, 2 * ry);
    PathGradientBrush brush(&path);
    brush.SetCenterPoint(PointF(x - rx * 0.38f, y - ry * 0.45f));
    brush.SetCenterColor(light);
    int cnt = path.GetPointCount();
    std::vector<Color> cols(cnt, dark);
    brush.SetSurroundColors(cols.data(), &cnt);
    g.FillPath(&brush, &path);
    if (gloss > 0) {
        SolidBrush gb(CA((int)(255 * gloss), 255, 255, 255));
        g.FillEllipse(&gb, x - rx * 0.34f - rx * 0.24f,
                      y - ry * 0.42f - ry * 0.13f, rx * 0.48f, ry * 0.26f);
    }
}

// 立体圆柱：柱面渐变 + 两端椭圆端面
static void tube3D(Graphics& g, float x1, float y1, float x2, float y2,
                   float radius, Color light, Color dark) {
    float dx = x2 - x1, dy = y2 - y1;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    GraphicsState st = g.Save();
    g.TranslateTransform(x1, y1);
    g.RotateTransform(atan2f(dy, dx) * 180.0f / 3.14159265f);
    RectF rc(0, -radius, len, 2 * radius);
    LinearGradientBrush b(rc, shade(dark, 0.75f), shade(dark, 0.75f), LinearGradientModeVertical);
    Color ic[3] = { shade(dark, 0.75f), light, shade(dark, 0.75f) };
    REAL pos[3] = { 0.0f, 0.32f, 1.0f };
    b.SetInterpolationColors(ic, pos, 3);
    g.FillRectangle(&b, rc);
    SolidBrush bl(light);
    g.FillEllipse(&bl, -radius * 0.4f, -radius, radius * 0.8f, 2 * radius);
    SolidBrush bd(shade(dark, 0.65f));
    g.FillEllipse(&bd, len - radius * 0.4f, -radius, radius * 0.8f, 2 * radius);
    g.Restore(st);
}

// 立体圆锥（路障锥）：渐变侧面 + 椭圆底面
static void cone3D(Graphics& g, float x, float baseY, float halfW, float height,
                   Color light, Color dark) {
    RectF rc(x - halfW, baseY - height, 2 * halfW, height);
    LinearGradientBrush b(rc, shade(dark, 0.7f), shade(dark, 0.7f), LinearGradientModeHorizontal);
    Color ic[3] = { shade(dark, 0.7f), light, shade(dark, 0.7f) };
    REAL pos[3] = { 0.0f, 0.38f, 1.0f };
    b.SetInterpolationColors(ic, pos, 3);
    PointF pts[3] = { PointF(x, baseY - height), PointF(x + halfW, baseY), PointF(x - halfW, baseY) };
    g.FillPolygon(&b, pts, 3);
    SolidBrush eb(shade(dark, 0.8f));
    g.FillEllipse(&eb, x - halfW, baseY - halfW * 0.28f, 2 * halfW, halfW * 0.56f);
}

// 地面投影阴影，让角色真正“站”在草地上
static void shadow3D(Graphics& g, float x, float y, float rx, float ry) {
    SolidBrush b(CA(56, 0, 0, 0));
    g.FillEllipse(&b, x - rx, y - ry, 2 * rx, 2 * ry);
}

// 填充四边形（透视格子 / 房子 / 出场区）
static void fillQuad(Graphics& g, PointF a, PointF b, PointF c, PointF d,
                     Color fill, Color* stroke) {
    PointF pts[4] = { a, b, c, d };
    SolidBrush br(fill);
    g.FillPolygon(&br, pts, 4);
    if (stroke) {
        Pen p(*stroke, 1.0f);
        g.DrawPolygon(&p, pts, 4);
    }
}

// 圆角矩形路径
static void roundRectPath(GraphicsPath& p, float x, float y, float w, float h, float r) {
    p.AddArc(x, y, 2 * r, 2 * r, 180, 90);
    p.AddArc(x + w - 2 * r, y, 2 * r, 2 * r, 270, 90);
    p.AddArc(x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r, 0, 90);
    p.AddArc(x, y + h - 2 * r, 2 * r, 2 * r, 90, 90);
    p.CloseFigure();
}

// 文字输出（普通 / 居中）
static void textOut(Graphics& g, const wchar_t* s, float x, float y, int size,
                    Color col, bool bold = false) {
    Font font(L"Microsoft YaHei", (REAL)size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    SolidBrush br(col);
    g.DrawString(s, -1, &font, PointF(x, y), &br);
}
static void textCenter(Graphics& g, const wchar_t* s, float cx, float cy, int size,
                       Color col, bool bold = false) {
    Font font(L"Microsoft YaHei", (REAL)size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    SolidBrush br(col);
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);
    RectF rc(cx - 260, cy - 30, 520, 60);
    g.DrawString(s, -1, &font, rc, &sf, &br);
}

// 阳光图标（球体化的太阳本体 + 光芒）
static void drawSunIcon(Graphics& g, float x, float y, float r) {
    Pen p(C(255, 193, 7), 3.0f);
    for (int i = 0; i < 10; i++) {
        float a = (float)i * 3.14159265f / 5;
        g.DrawLine(&p, x + cosf(a) * (r + 1), y + sinf(a) * (r + 1),
                   x + cosf(a) * (r + 7), y + sinf(a) * (r + 7));
    }
    ball3D(g, x, y, r, r, C(255, 245, 157), C(249, 168, 37), 0.42f);
}

// ============================== 角色绘制 ==================================
static void drawSunflower(Graphics& g, float x, float y, double t, float scale) {
    float bob = (float)(sin(t * 2 + x * 0.01) * 2);
    GraphicsState st = g.Save();
    g.TranslateTransform(x, y + bob);
    g.ScaleTransform(scale, scale);
    shadow3D(g, 0, 28, 20, 6);
    tube3D(g, -2, 26, 0, 3, 3.5f, C(102, 187, 106), C(46, 125, 50));
    // 两片叶子
    SolidBrush dark(C(46, 125, 50)), light(C(76, 175, 80));
    g.FillEllipse(&dark, -23.f, 9.5f, 24.f, 11.f);
    g.FillEllipse(&light, -22.f, 10.f, 20.f, 8.f);
    // 12 片立体花瓣
    for (int i = 0; i < 12; i++) {
        float a = (float)i * 3.14159265f / 6;
        GraphicsState ps = g.Save();
        g.TranslateTransform(cosf(a) * 16, sinf(a) * 16);
        g.RotateTransform(a * 180.0f / 3.14159265f);
        ball3D(g, 0, 0, 9, 6, (i % 2) ? C(255, 241, 118) : C(255, 224, 130), C(249, 168, 37), 0.26f);
        g.Restore(ps);
    }
    // 立体花盘 + 种子纹理
    ball3D(g, 0, 0, 12.5f, 12.5f, C(184, 121, 60), C(109, 63, 22), 0.22f);
    for (int ring = 0; ring < 3; ring++) {
        float rr = 3 + ring * 3.4f;
        int count = 6 + ring * 4;
        for (int i = 0; i < count; i++) {
            float a = (float)i * 2 * 3.14159265f / count + ring * 0.4f;
            SolidBrush sb((ring % 2) ? C(60, 32, 10) : C(245, 200, 130));
            g.FillEllipse(&sb, cosf(a) * rr - 1.2f, sinf(a) * rr - 1.2f, 2.4f, 2.4f);
        }
    }
    g.Restore(st);
}

// ice=true 画寒冰版本
static void drawPeashooter(Graphics& g, float x, float y, double t, float scale, bool ice) {
    float bob = (float)(sin(t * 2 + x * 0.01) * 1.5);
    GraphicsState st = g.Save();
    g.TranslateTransform(x, y + bob);
    g.ScaleTransform(scale, scale);
    shadow3D(g, 5, 27, 22, 6);
    Color stemL = ice ? C(125, 211, 252) : C(129, 198, 132);
    Color stemD = ice ? C(2, 132, 199)   : C(46, 125, 50);
    Color headL = ice ? C(179, 229, 252) : C(165, 214, 167);
    Color headD = ice ? C(2, 136, 209)   : C(46, 125, 50);
    tube3D(g, -2, 26, -1, 3, 4, stemL, stemD);
    SolidBrush dark(stemD), light(stemL);
    g.FillEllipse(&dark, -22.f, 10.5f, 22.f, 11.f);
    g.FillEllipse(&light, -21.f, 11.f, 18.f, 8.f);
    ball3D(g, -4, -1, 18, 17, headL, headD, 0.34f);
    tube3D(g, 6, 0, 31, 0, 9, ice ? C(129, 212, 250) : C(129, 198, 132),
           ice ? C(1, 87, 155) : C(27, 94, 32));
    SolidBrush mouth(ice ? C(1, 58, 99) : C(18, 58, 18));
    g.FillEllipse(&mouth, 27, -8, 8, 16);
    ball3D(g, -11, -8, 3.6f, 4, C(255, 255, 255), C(224, 224, 224), 0.55f);
    SolidBrush pupil(C(21, 26, 18));
    g.FillEllipse(&pupil, -12.8f, -9.8f, 3.6f, 3.6f);
    if (ice) {
        SolidBrush crystal(CA(230, 225, 245, 254));
        Pen cp(C(129, 212, 250), 1.0f);
        for (float dx : { -12.0f, -2.0f, 8.0f }) {
            PointF tri[3] = { PointF(dx, -16), PointF(dx - 4, -25), PointF(dx + 3, -22) };
            g.FillPolygon(&crystal, tri, 3);
            g.DrawPolygon(&cp, tri, 3);
        }
    }
    g.Restore(st);
}

static void drawWallnut(Graphics& g, float x, float y, double t, double ratio, float scale) {
    GraphicsState st = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(scale, scale);
    shadow3D(g, 0, 28, 23, 6);
    ball3D(g, 0, -2, 24, 29, C(232, 180, 120), C(141, 85, 36), 0.4f);
    Pen grain(CA(102, 122, 74, 30), 2.0f);
    g.DrawLine(&grain, -14, -14, -10, 8);
    g.DrawLine(&grain, 13, -16, 14, 7);
    ball3D(g, -8, -3, 3.4f, 3.8f, C(125, 90, 60), C(62, 39, 35), 0.3f);
    ball3D(g, 8, -3, 3.4f, 3.8f, C(125, 90, 60), C(62, 39, 35), 0.3f);
    Pen mouth(C(78, 52, 46), 2.0f);
    g.DrawLine(&mouth, -6, 9, 6, 9);
    // 血量越低裂纹越多
    double damage = 1 - ratio;
    Pen crack(C(91, 52, 19), 2.0f);
    if (damage > 0.3) {
        g.DrawLine(&crack, -20, -6, -10, 0);
        g.DrawLine(&crack, -10, 0, -15, 12);
    }
    if (damage > 0.6) {
        g.DrawLine(&crack, 20, -10, 9, -2);
        g.DrawLine(&crack, 9, -2, 16, 10);
    }
    if (damage > 0.85) {
        g.DrawLine(&crack, -4, -28, 2, -16);
        g.DrawLine(&crack, 2, -16, -3, -6);
    }
    g.Restore(st);
}

static void drawPotatoMine(Graphics& g, float x, float y, double t, bool armed,
                           double remain, float scale) {
    GraphicsState st = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(scale, scale);
    if (!armed) {
        // 未出土：土堆 + 颗粒 + 倒计时
        shadow3D(g, 0, 14, 20, 5);
        ball3D(g, 0, 6, 20, 11, C(185, 136, 82), C(109, 74, 36), 0.18f);
        SolidBrush speck(CA(115, 90, 60, 30));
        for (auto& p : { std::pair<float,float>(-14,8), std::pair<float,float>(-6,13),
                         std::pair<float,float>(8,11), std::pair<float,float>(15,6) }) {
            g.FillEllipse(&speck, p.first - 2.f, p.second - 2.f, 4.f, 4.f);
        }
        SolidBrush red(C(224, 82, 82));
        g.FillEllipse(&red, -5.f, 2.f, 10.f, 6.f);
        wchar_t buf[16];
        swprintf(buf, 16, L"%ds", (int)ceil(remain));
        textCenter(g, buf, 0, -18, 12, C(255, 255, 255), true);
    } else {
        // 已出土：球形土豆 + 引信火花 + 眼睛，轻微抖动
        float shake = (float)(sin(t * 12) * 1.2);
        g.TranslateTransform(shake, 0);
        shadow3D(g, 0, 24, 19, 6);
        ball3D(g, 0, 2, 18, 17, C(217, 165, 102), C(122, 79, 34), 0.3f);
        Pen mouth(C(93, 58, 22), 2.0f);
        g.DrawLine(&mouth, -11, 12, 4, 11);
        ball3D(g, -6, -1, 3, 3.5f, C(255, 255, 255), C(187, 187, 187), 0.5f);
        ball3D(g, 7, -1, 3, 3.5f, C(255, 255, 255), C(187, 187, 187), 0.5f);
        SolidBrush pupil(C(32, 22, 12));
        g.FillEllipse(&pupil, -7.5f, -2.5f, 3.f, 3.f);
        g.FillEllipse(&pupil, 5.5f, -2.5f, 3.f, 3.f);
        SolidBrush spark(C(255, 112, 67));
        float rr = 3 + (float)(sin(t * 14));
        g.FillEllipse(&spark, -rr, -17 - rr, 2 * rr, 2 * rr);
    }
    g.Restore(st);
}

static void drawZombie(Graphics& g, const Zombie& z, double t) {
    Proj pos = worldToScreen(z.row, z.gx);
    float bob = (float)(sin(t * 7 + z.row) * 2);
    float swing = (float)sin(t * 8 + z.row);
    GraphicsState st = g.Save();
    g.TranslateTransform(pos.x, pos.y + bob * pos.scale);
    g.ScaleTransform(pos.scale, pos.scale);

    Color skinL = C(189, 214, 163), skinD = C(107, 143, 94);
    Color clothL = C(143, 163, 170), clothD = C(69, 90, 100);

    shadow3D(g, 0, 36, 20, 6);
    tube3D(g, -4, 18, -9 + swing * 5, 36, 4.5f, clothL, clothD);
    tube3D(g, 5, 18, 10 - swing * 5, 36, 4.5f, clothL, clothD);
    // 躯干
    {
        RectF rc(-14, -12, 28, 34);
        LinearGradientBrush b(rc, clothD, clothL, LinearGradientModeHorizontal);
        Color ic[3] = { clothD, clothL, clothD };
        REAL pp[3] = { 0, 0.35f, 1 };
        b.SetInterpolationColors(ic, pp, 3);
        GraphicsPath path;
        roundRectPath(path, -14, -12, 28, 34, 7);
        g.FillPath(&b, &path);
    }
    Pen tear(CA(115, 30, 45, 50), 1.5f);
    g.DrawLine(&tear, -8, 4, -3, 10);
    g.DrawLine(&tear, -3, 10, -7, 16);
    // 双臂与手掌
    tube3D(g, -11, -6, -29 - swing * 2, -10, 4, skinL, skinD);
    tube3D(g, 11, -4, 28 - swing * 2, -8, 4, skinL, skinD);
    ball3D(g, -30 - swing * 2, -10, 5, 4, skinL, skinD, 0.15f);
    ball3D(g, 29 - swing * 2, -8, 5, 4, skinL, skinD, 0.15f);
    // 脖子与头
    tube3D(g, 0, -11, 0, -19, 4, skinD, C(78, 107, 69));
    ball3D(g, 0, -27, 15.5f, 15, skinL, skinD, 0.26f);
    ball3D(g, -6, -28, 3.4f, 3.6f, C(255, 255, 255), C(215, 204, 200), 0.5f);
    ball3D(g, 5, -28, 3.4f, 3.6f, C(255, 255, 255), C(215, 204, 200), 0.5f);
    SolidBrush pupil(C(26, 26, 26));
    g.FillEllipse(&pupil, -7.7f, -29.7f, 3.4f, 3.4f);
    g.FillEllipse(&pupil, 3.3f, -29.7f, 3.4f, 3.4f);
    Pen lip(C(93, 107, 82), 2.0f);
    g.DrawLine(&lip, -5, -18, 5, -18);
    // 路障锥
    if (z.cone) {
        cone3D(g, 0, -38, 13, 26, C(255, 183, 77), C(201, 106, 0));
        SolidBrush band(C(255, 243, 224));
        PointF pts[4] = { PointF(-8.3f, -46), PointF(8.3f, -46), PointF(10.4f, -42), PointF(-10.4f, -42) };
        g.FillPolygon(&band, pts, 4);
    }
    // 寒冰减速光晕
    if (z.slowTimer > 0) {
        SolidBrush glow(CA(77, 90, 200, 255));
        g.FillEllipse(&glow, -20, -47, 40, 40);
        Pen frost(C(179, 229, 252), 2.0f);
        g.DrawLine(&frost, -14, -44, -18, -49);
        g.DrawLine(&frost, 14, -44, 18, -49);
    }
    // 血条
    if (z.hp < z.maxHp) {
        SolidBrush bg(CA(115, 0, 0, 0));
        g.FillRectangle(&bg, -20.f, -74.f, 40.f, 5.f);
        SolidBrush hp(z.slowTimer > 0 ? C(125, 211, 252) : C(124, 252, 0));
        g.FillRectangle(&hp, -20.f, -74.f, (float)(40 * std::max(0.0, z.hp / z.maxHp)), 5.f);
    }
    g.Restore(st);
}

// ============================== 主绘制函数 ================================
static void draw(Graphics& g, double t) {
    // 天空与地面底色
    SolidBrush sky(C(191, 232, 255)), ground(C(79, 155, 63));
    g.FillRectangle(&sky, 0.f, (float)TOP, (float)W, FAR_Y - TOP);
    g.FillRectangle(&ground, 0.f, FAR_Y, (float)W, (float)H - FAR_Y);

    float nl, nr, ny, ns, fl, fr, fy, fs;
    rowBounds(0, nl, nr, ny, ns);
    rowBounds(1, fl, fr, fy, fs);

    // 右侧僵尸出场区
    fillQuad(g, PointF(nr, ny), PointF(W, ny), PointF(W, fy), PointF(fr, fy), C(77, 143, 59), nullptr);
    // 左侧房子 + 门
    fillQuad(g, PointF(HOUSE_NEAR_LEFT, ny), PointF(nl, ny), PointF(fl, fy), PointF(HOUSE_FAR_LEFT, fy),
             C(200, 160, 106), &C(139, 90, 43));
    {
        float d0l, d0r, d0y, d0s, d1l, d1r, d1y, d1s;
        rowBounds(0.05f, d0l, d0r, d0y, d0s);
        rowBounds(0.45f, d1l, d1r, d1y, d1s);
        fillQuad(g,
                 PointF(lerpf(HOUSE_NEAR_LEFT, d0l, 0.25f), d0y),
                 PointF(lerpf(HOUSE_NEAR_LEFT, d0r, 0.85f), d0y),
                 PointF(lerpf(HOUSE_FAR_LEFT, d1r, 0.85f), d1y),
                 PointF(lerpf(HOUSE_FAR_LEFT, d1l, 0.25f), d1y),
                 C(107, 68, 32), &C(74, 45, 18));
    }

    // 草地格子：从远到近画，符合透视遮挡
    for (int r = ROWS - 1; r >= 0; r--) {
        for (int c = 0; c < COLS; c++) {
            Color shadeCol = ((r + c) % 2) ? C(123, 204, 91) : C(111, 190, 80);
            Color edge = C(35, 90, 30);
            Quad q = cellQuad(r, c);
            fillQuad(g, q.fl, q.fr, q.nr, q.nl, shadeCol, &edge);
        }
    }

    // 鼠标悬停高亮
    if (g_state == ST_PLAYING && g_mouseX >= 0) {
        int hr, hc;
        if (screenToCell(g_mouseX, g_mouseY, hr, hc)) {
            Color fill, line;
            switch (g_selected) {
            case PT_SUN:    fill = CA(82, 255, 216, 61);  line = C(255, 216, 61); break;
            case PT_PEA:    fill = CA(90, 102, 187, 106); line = C(165, 214, 167); break;
            case PT_ICE:    fill = CA(107, 125, 211, 252);line = C(125, 211, 252); break;
            case PT_POTATO: fill = CA(107, 217, 165, 102);line = C(217, 165, 102); break;
            default:        fill = CA(97, 201, 139, 70);  line = C(224, 164, 92); break;
            }
            Quad q = cellQuad(hr, hc);
            fillQuad(g, q.fl, q.fr, q.nr, q.nl, fill, &line);
        }
    }

    // 实体：从远到近绘制
    for (int r = ROWS - 1; r >= 0; r--) {
        for (int c = 0; c < COLS; c++) {
            Plant* p = g_plants[r][c];
            if (!p) continue;
            Proj pos = worldToScreen(r, c + 0.5);
            switch (p->type) {
            case PT_SUN:    drawSunflower(g, pos.x, pos.y, t, pos.scale); break;
            case PT_PEA:    drawPeashooter(g, pos.x, pos.y, t, pos.scale, false); break;
            case PT_ICE:    drawPeashooter(g, pos.x, pos.y, t, pos.scale, true); break;
            case PT_POTATO: drawPotatoMine(g, pos.x, pos.y, t, p->armed, POTATO_ARM_TIME - p->armTimer, pos.scale); break;
            default:        drawWallnut(g, pos.x, pos.y, t, p->hp / p->maxHp, pos.scale); break;
            }
            if (p->hp < p->maxHp) {
                float bw = 44 * pos.scale, bh = 5 * pos.scale;
                float bx = pos.x - bw / 2, by = pos.y - 36 * pos.scale;
                SolidBrush bg(CA(115, 0, 0, 0));
                g.FillRectangle(&bg, bx, by, bw, bh);
                SolidBrush hp(C(139, 195, 74));
                g.FillRectangle(&hp, bx, by, (REAL)(bw * std::max(0.0, p->hp / p->maxHp)), bh);
            }
        }
        // 子弹（3D 小球）
        for (const Bullet& b : g_bullets) {
            if (b.row != r) continue;
            Proj pos = worldToScreen(r, b.gx);
            float rr = 7 * pos.scale;
            ball3D(g, pos.x, pos.y - 10 * pos.scale, rr, rr,
                   b.ice ? C(225, 245, 254) : C(212, 255, 138),
                   b.ice ? C(2, 136, 209) : C(85, 139, 47), 0.55f);
        }
        for (const Zombie& z : g_zombies) if (z.row == r) drawZombie(g, z, t);
    }

    // 爆炸特效（画在角色上方）
    for (const Boom& b : g_booms) {
        float k = (float)(1 - b.life / 0.5);
        float bx = (float)b.x, by = (float)b.y;
        float a = (float)(255 * std::max(0.f, 1.f - k));
        SolidBrush outer(CA((int)a, 255, 152, 0));
        float ro = (12.f + 40.f * k) * b.scale;
        g.FillEllipse(&outer, bx - ro, by - ro, 2 * ro, 2 * ro);
        SolidBrush inner(CA((int)a, 255, 224, 130));
        float ri = (6.f + 22.f * k) * b.scale;
        g.FillEllipse(&inner, bx - ri, by - ri, 2 * ri, 2 * ri);
    }

    // 阳光（屏幕空间）
    for (const Sun& s : g_suns) {
        // 用颜色 alpha 近似 globalAlpha
        GraphicsState st = g.Save();
        drawSunIcon(g, (float)s.x, (float)s.y, 14);
        g.Restore(st);
    }

    // 顶部信息栏
    SolidBrush bar(CA(230, 20, 60, 20));
    g.FillRectangle(&bar, 0, 0, W, TOP);
    drawSunIcon(g, 30, 30, 12);
    textOut(g, std::to_wstring((int)g_sun).c_str(), 50, 15, 21, C(255, 255, 255), true);

    // 五张卡片
    for (int i = 0; i < 5; i++) {
        const Card& card = cards[i];
        bool selected = ((int)g_selected == i);
        bool affordable = g_sun >= card.cost;
        GraphicsPath path;
        roundRectPath(path, card.x, card.y, card.w, card.h, 10);
        SolidBrush bg(selected ? C(139, 224, 90) : C(63, 122, 52));
        g.FillPath(&bg, &path);
        Pen edge(selected ? C(255, 242, 122) : C(44, 90, 38), selected ? 3.0f : 2.0f);
        g.DrawPath(&edge, &path);
        textOut(g, card.label, card.x + 10, card.y + 5, 14,
                affordable ? C(255, 255, 255) : C(150, 150, 150), true);
        wchar_t costLine[64];
        swprintf(costLine, 64, L"阳光 %d  %s", card.cost, card.desc);
        textOut(g, costLine, card.x + 10, card.y + 24, 12,
                affordable ? C(255, 227, 110) : C(140, 125, 70));
    }

    // 状态文字（天空区域）
    wchar_t buf[128];
    swprintf(buf, 128, L"击退 %d / %d", g_kills, WIN_KILLS);
    textOut(g, buf, 30, 66, 15, C(27, 94, 32), true);
    swprintf(buf, 128, L"时间 %d 秒", (int)g_elapsed);
    textOut(g, buf, 30, 88, 15, C(27, 94, 32), true);

    swprintf(buf, 128, g_normalKills >= CONE_TRIGGER ? L"路障已出现" : L"路障 %d/%d",
             g_normalKills, CONE_TRIGGER);
    textOut(g, buf, 200, 66, 13, (g_normalKills >= CONE_TRIGGER) ? C(230, 81, 0) : C(27, 94, 32));
    swprintf(buf, 128, g_kills >= MULTI_ZOMBIE_UNLOCK ? L"每路 不限" : L"每路 1只");
    textOut(g, buf, 200, 88, 13, (g_kills >= MULTI_ZOMBIE_UNLOCK) ? C(230, 81, 0) : C(27, 94, 32));

    if (g_zombieStarted) {
        textOut(g, L"僵尸已出现", 370, 66, 13, C(230, 81, 0));
    } else {
        swprintf(buf, 128, L"僵尸解锁：向日葵 %d/%d · %s",
                 std::min(g_sunflowersPlanted, SUNFLOWERS_TO_START), SUNFLOWERS_TO_START,
                 g_sun >= 25 ? L"阳光达标" : L"需25阳光");
        textOut(g, buf, 370, 66, 13, C(27, 94, 32));
    }

    // 暂停按钮
    {
        GraphicsPath path;
        roundRectPath(path, pauseBtn.x, pauseBtn.y, pauseBtn.w, pauseBtn.h, 10);
        SolidBrush bg(C(255, 212, 71));
        g.FillPath(&bg, &path);
        textOut(g, L"暂停", pauseBtn.x + 26, pauseBtn.y + 12, 15, C(90, 58, 0), true);
    }

    // 提示文字
    for (const Floater& f : g_floaters) {
        int a = (int)(255 * std::min(1.0, f.life * 1.5));
        Color col(f.color.GetR(), f.color.GetG(), f.color.GetB());
        textCenter(g, f.text.c_str(), (float)f.x, (float)f.y, 16, CA(a, col.GetR(), col.GetG(), col.GetB()), true);
    }

    // 开始 / 暂停 / 结束 覆盖层
    if (g_state == ST_START || g_state == ST_OVER) {
        SolidBrush overlay(CA(220, 18, 42, 18));
        g.FillRectangle(&overlay, 0, 0, W, H);
        if (g_state == ST_START) {
            textCenter(g, L"植物大战僵尸 · C++ 3D 迷你版", W / 2, 90, 38, C(255, 227, 110), true);
            textCenter(g, L"透视 3D 草地 + 立体角色：球体光影、圆柱肢体、地面投影，越远的行越小。", W / 2, 150, 15, C(255, 255, 255));
            textCenter(g, L"1 向日葵(50)  2 豌豆射手(100)  3 坚果墙(50)  4 寒冰豌豆(175)  5 土豆地雷(25)", W / 2, 180, 15, C(255, 255, 255));
            textCenter(g, L"种下 3 株向日葵且拥有 25 阳光后，第一只僵尸才会出现。", W / 2, 210, 15, C(255, 255, 255));
            textCenter(g, L"向日葵 3~12.5 秒首次产阳光，之后约每 24 秒产 25 阳光。", W / 2, 240, 15, C(255, 255, 255));
            textCenter(g, L"土豆地雷埋 12 秒后出土，踩到即爆炸，一击秒杀路障僵尸。", W / 2, 270, 15, C(255, 255, 255));
            textCenter(g, L"普通僵尸 120 血；路障僵尸 180 血，击退 8 只普通后出现。", W / 2, 300, 15, C(255, 255, 255));
            textCenter(g, L"击退 100 只获胜；快捷键 1~5 选植物，P 暂停 / 继续。", W / 2, 318, 15, C(255, 255, 255));
        } else {
            textCenter(g, g_win ? L"胜利！守住了房子" : L"游戏失败", W / 2, 180, 40,
                       g_win ? C(255, 227, 110) : C(255, 154, 154), true);
            wchar_t res[128];
            swprintf(res, 128, L"击退僵尸：%d 只    存活时间：%d 秒", g_kills, (int)g_elapsed);
            textCenter(g, res, W / 2, 250, 18, C(255, 255, 255));
        }
        // 按钮
        GraphicsPath path;
        roundRectPath(path, startBtn.x, startBtn.y, startBtn.w, startBtn.h, 28);
        SolidBrush btn(C(255, 212, 71));
        g.FillPath(&btn, &path);
        textCenter(g, startBtn.label, startBtn.x + startBtn.w / 2, startBtn.y + startBtn.h / 2,
                   18, C(90, 58, 0), true);
    } else if (g_state == ST_PAUSED) {
        SolidBrush overlay(CA(123, 0, 0, 0));
        g.FillRectangle(&overlay, 0, 0, W, H);
        textCenter(g, L"已暂停 · 点击画面或按 P 继续", W / 2, H / 2, 34, C(255, 255, 255), true);
    }
}

// ============================== 窗口消息处理 ==============================
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    static ULONGLONG lastTick = 0;

    switch (msg) {
    case WM_CREATE:
        SetTimer(hwnd, 1, 16, nullptr);   // 约 60 FPS
        lastTick = GetTickCount64();
        return 0;

    case WM_TIMER: {
        ULONGLONG now = GetTickCount64();
        double dt = (now - lastTick) / 1000.0;
        lastTick = now;
        if (dt > 0.05) dt = 0.05;         // 防止切后台后一次性跳帧
        if (g_state == ST_PLAYING) update(dt);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        // 双缓冲：先画到内存 DC 再整体拷贝，避免闪烁
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
        HBITMAP old = (HBITMAP)SelectObject(mem, bmp);
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        draw(g, GetTickCount64() / 1000.0);
        BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE:
        g_mouseX = (float)GET_X_LPARAM(lParam);
        g_mouseY = (float)GET_Y_LPARAM(lParam);
        return 0;

    case WM_LBUTTONDOWN: {
        float x = (float)GET_X_LPARAM(lParam);
        float y = (float)GET_Y_LPARAM(lParam);
        if (g_state == ST_START || g_state == ST_OVER) {
            if (inRect(x, y, startBtn)) {
                resetGame();
                g_state = ST_PLAYING;
            }
            return 0;
        }
        if (g_state == ST_PAUSED) {
            g_state = ST_PLAYING;          // 点击画面继续
            return 0;
        }
        // 游戏中：优先收集阳光
        for (int i = (int)g_suns.size() - 1; i >= 0; i--) {
            double dx = x - g_suns[i].x, dy = y - g_suns[i].y;
            if (sqrt(dx * dx + dy * dy) < 26) {
                g_sun += g_suns[i].value;
                wchar_t buf[16];
                swprintf(buf, 16, L"+%d", g_suns[i].value);
                addFloater(buf, g_suns[i].x, g_suns[i].y, C(255, 242, 122));
                g_suns.erase(g_suns.begin() + i);
                return 0;
            }
        }
        // 卡片 / 暂停按钮
        for (int i = 0; i < 5; i++)
            if (inRect(x, y, cards[i])) { g_selected = (PlantType)i; return 0; }
        if (inRect(x, y, pauseBtn)) { g_state = ST_PAUSED; return 0; }
        // 草地点击 -> 种植
        int r, c;
        if (screenToCell(x, y, r, c)) plantAt(r, c);
        return 0;
    }

    case WM_KEYDOWN:
        switch (wParam) {
        case '1': g_selected = PT_SUN;    break;
        case '2': g_selected = PT_PEA;    break;
        case '3': g_selected = PT_NUT;    break;
        case '4': g_selected = PT_ICE;    break;
        case '5': g_selected = PT_POTATO; break;
        case 'P':
        case 'p':
            if (g_state == ST_PLAYING) g_state = ST_PAUSED;
            else if (g_state == ST_PAUSED) g_state = ST_PLAYING;
            break;
        case 'R':
        case 'r':
            if (g_state == ST_OVER) { resetGame(); g_state = ST_PLAYING; }
            break;
        case VK_ESCAPE:
            PostQuitMessage(0);
            break;
        }
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, 1);
        // 释放所有存活植物
        for (int r = 0; r < ROWS; r++)
            for (int c = 0; c < COLS; c++)
                delete g_plants[r][c];
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ============================== 程序入口 ==================================
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    // 初始化 GDI+
    GdiplusStartupInput gsi;
    ULONG_PTR token;
    GdiplusStartup(&token, &gsi, nullptr);
    srand((unsigned)time(nullptr));

    // 注册窗口类
    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"PVZ3DWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    RegisterClassEx(&wc);

    // 计算窗口大小，使客户区恰好为 W x H
    RECT rc = { 0, 0, W, H };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowEx(0, L"PVZ3DWindow", L"植物大战僵尸 · C++ 3D 迷你版",
                               WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
                               CW_USEDEFAULT, CW_USEDEFAULT,
                               rc.right - rc.left, rc.bottom - rc.top,
                               nullptr, nullptr, hInst, nullptr);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    // 初始化游戏状态
    resetGame();

    // 消息循环
    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    GdiplusShutdown(token);
    return 0;
}
