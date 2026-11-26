// ============================================================
//  植物大战僵尸 · 控制台迷你版 (C++ 单文件，可直接编译运行)
//  编译示例(MinGW): g++ -std=c++17 -O2 pvz_mini.cpp -o pvz_mini.exe
//  运行: pvz_mini.exe
//  说明: 使用 Windows 控制台 API 做光标定位与着色，无需第三方库。
// ============================================================

#include <windows.h>   // 控制台光标、颜色、Sleep
#include <conio.h>     // _kbhit / _getch，无需回车即可读取按键
#include <iostream>
#include <iomanip>
#include <vector>
#include <string>
#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <ctime>

using namespace std;

// ===================== 游戏参数（可自行调整） =====================
const int    ROWS = 5;                 // 草地行数
const int    COLS = 9;                 // 草地列数（僵尸从右侧进入）
const int    WIN_KILLS = 20;           // 击退多少只僵尸算胜利

const int    COST_SUNFLOWER = 50;      // 向日葵花费
const int    COST_PEASHOOTER = 100;    // 豌豆射手花费
const int    COST_WALLNUT = 50;        // 坚果墙花费

const int    SUNFLOWER_HP = 60;        // 向日葵生命值
const int    PEASHOOTER_HP = 100;      // 豌豆射手生命值
const int    WALLNUT_HP = 400;         // 坚果墙生命值（超高，专门挡僵尸）
const int    ZOMBIE_HP = 60;           // 僵尸生命值
const int    BULLET_DAMAGE = 30;       // 一颗豌豆的伤害（两发打死一只）

const double SUNFLOWER_INTERVAL = 5.0; // 向日葵每 5 秒产 25 阳光
const double SKY_SUN_INTERVAL   = 9.0; // 天降阳光间隔
const double SHOOT_INTERVAL     = 1.2; // 豌豆射手射击间隔
const double BULLET_SPEED       = 9.0; // 子弹速度：格/秒
const double ZOMBIE_BASE_SPEED  = 0.55;// 僵尸基础速度：格/秒
const double CHEW_DAMAGE        = 12.0;// 僵尸每次啃咬伤害
const double CHEW_INTERVAL      = 0.5; // 啃咬间隔

// ===================== 控制台辅助函数 =====================
static HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);

// 把光标移动到 (x, y)，坐标从 0 开始
void gotoxy(int x, int y) {
    COORD pos;
    pos.X = static_cast<SHORT>(x);
    pos.Y = static_cast<SHORT>(y);
    SetConsoleCursorPosition(hOut, pos);
}

// 设置文字/背景颜色（使用 Windows 控制台属性位）
void setColor(WORD attr) {
    SetConsoleTextAttribute(hOut, attr);
}

// 隐藏闪烁光标，画面更干净
void hideCursor() {
    CONSOLE_CURSOR_INFO info;
    info.dwSize = 1;
    info.bVisible = FALSE;
    SetConsoleCursorInfo(hOut, &info);
}

// 清屏
void clearScreen() {
    system("cls");
}

// 输出一行并补空格，覆盖上一帧残留内容
void printLine(const string& text) {
    cout << text;
    int pad = 78 - static_cast<int>(text.size());
    if (pad > 0) cout << string(pad, ' ');
    cout << '\n';
}

// 常用颜色组合
const WORD C_WHITE  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
const WORD C_GREEN  = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
const WORD C_YELLOW = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
const WORD C_RED    = FOREGROUND_RED | FOREGROUND_INTENSITY;
const WORD C_CYAN   = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
const WORD C_BROWN  = FOREGROUND_RED | FOREGROUND_GREEN; // 坚果墙的棕黄色
const WORD C_GRASS  = FOREGROUND_GREEN;              // 普通草地颜色（暗绿）
const WORD C_BGSEL  = BACKGROUND_BLUE;               // 光标所在格的背景色

// 如果当前格是光标选中格，就叠加蓝色背景
WORD cellAttr(WORD fg, bool selected) {
    return selected ? static_cast<WORD>(fg | C_BGSEL) : fg;
}

// ===================== 数据结构 =====================
enum class PlantType {
    Empty,       // 空格子
    Sunflower,   // 向日葵：定期产阳光
    Peashooter,  // 豌豆射手：自动攻击同一行僵尸
    Wallnut      // 坚果墙：高血量肉盾，不产阳光也不攻击
};

// 植物状态：类型、生命值、计时器（产阳光或射击共用）
struct Plant {
    PlantType type = PlantType::Empty;
    int  hp = 0;
    double timer = 0.0;
};

// 豌豆子弹：所在行 + 横向坐标（单位：格，浮点方便平滑移动）
struct Bullet {
    int row;
    double x;
};

// 僵尸：所在行、横向坐标、速度、血量、啃咬冷却
struct Zombie {
    int row;
    double x;
    double speed;
    int hp;
    double attackTimer = 0.0;
};

// ===================== 游戏主体 =====================
class Game {
public:
    Plant grid[ROWS][COLS];     // 草地网格
    vector<Bullet> bullets;     // 当前所有子弹
    vector<Zombie> zombies;     // 当前所有僵尸

    int sun = 150;              // 初始阳光，够种一株向日葵 + 一株豌豆射手
    int kills = 0;              // 已击退僵尸数
    int selected = 1;           // 1=向日葵，2=豌豆射手
    int curRow = 2, curCol = 0; // 光标位置

    double elapsed = 0.0;       // 游戏进行时间
    double spawnTimer = 0.0;    // 僵尸生成计时
    double skySunTimer = 0.0;   // 天降阳光计时

    bool running = true;        // 主循环是否继续
    bool paused = false;        // 是否暂停
    bool won = false;           // 是否胜利

    string msg;                 // 屏幕底部提示语
    double msgTimer = 0.0;      // 提示语剩余显示时间

    Game() { reset(); }

    // 初始化/重置局面
    void reset() {
        for (int r = 0; r < ROWS; ++r)
            for (int c = 0; c < COLS; ++c)
                grid[r][c] = Plant{};

        bullets.clear();
        zombies.clear();
        sun = 150;
        kills = 0;
        selected = 1;
        curRow = 2;
        curCol = 0;
        elapsed = 0.0;
        spawnTimer = 0.0;
        skySunTimer = 0.0;
        running = true;
        paused = false;
        won = false;
        msg = "用 1/2/3 选植物，方向键移动，空格种植";
        msgTimer = 4.0;
    }

    void setMessage(const string& s) {
        msg = s;
        msgTimer = 2.0;
    }

    // ---------- 键盘输入 ----------
    void handleInput() {
        if (!_kbhit()) return;

        int ch = _getch();

        // 方向键会先返回 0 或 224，再返回具体键码
        if (ch == 0 || ch == 224) {
            int code = _getch();
            switch (code) {
            case 72: curRow = max(0, curRow - 1); break;     // ↑
            case 80: curRow = min(ROWS - 1, curRow + 1); break; // ↓
            case 75: curCol = max(0, curCol - 1); break;     // ←
            case 77: curCol = min(COLS - 1, curCol + 1); break; // →
            }
            return;
        }

        switch (ch) {
        case '1':
            selected = 1;
            setMessage("已选择：向日葵（50 阳光）");
            break;
        case '2':
            selected = 2;
            setMessage("已选择：豌豆射手（100 阳光）");
            break;
        case '3':
            selected = 3;
            setMessage("已选择：坚果墙（50 阳光，超耐啃）");
            break;
        case 'w': case 'W':
            curRow = max(0, curRow - 1); break;
        case 's': case 'S':
            curRow = min(ROWS - 1, curRow + 1); break;
        case 'a': case 'A':
            curCol = max(0, curCol - 1); break;
        case 'd': case 'D':
            curCol = min(COLS - 1, curCol + 1); break;
        case ' ':                 // 空格种植
        case '\r':                // 回车种植
        case '\n':
            plantAtCursor();
            break;
        case 'p': case 'P':
            paused = !paused;
            setMessage(paused ? "游戏已暂停" : "游戏继续");
            break;
        case 27:                  // ESC 直接退出程序
            std::exit(0);
        }
    }

    // 在光标处种植
    void plantAtCursor() {
        Plant& p = grid[curRow][curCol];
        if (p.type != PlantType::Empty) {
            setMessage("这个格子已经有植物了");
            return;
        }

        int cost = (selected == 1) ? COST_SUNFLOWER
                 : (selected == 2) ? COST_PEASHOOTER : COST_WALLNUT;
        if (sun < cost) {
            setMessage("阳光不足，再等等吧！");
            return;
        }

        sun -= cost;
        if (selected == 1) {
            p = Plant{PlantType::Sunflower, SUNFLOWER_HP, 0.0};
            setMessage("种下一株向日葵");
        } else if (selected == 2) {
            p = Plant{PlantType::Peashooter, PEASHOOTER_HP, 0.0};
            setMessage("种下一株豌豆射手");
        } else {
            p = Plant{PlantType::Wallnut, WALLNUT_HP, 0.0};
            setMessage("种下一堵坚果墙，扛住僵尸！");
        }
    }

    // ---------- 每帧逻辑更新 ----------
    void update(double dt) {
        if (msgTimer > 0.0) msgTimer -= dt;
        elapsed += dt;

        // 1) 天降阳光：保证即使没有向日葵也不会卡死
        skySunTimer += dt;
        if (skySunTimer >= SKY_SUN_INTERVAL) {
            skySunTimer -= SKY_SUN_INTERVAL;
            sun += 25;
            setMessage("天降阳光 +25");
        }

        // 2) 植物行为：向日葵产阳光 / 豌豆射手开火
        for (int r = 0; r < ROWS; ++r) {
            for (int c = 0; c < COLS; ++c) {
                Plant& p = grid[r][c];
                if (p.type == PlantType::Empty) continue;

                if (p.type == PlantType::Sunflower) {
                    p.timer += dt;
                    if (p.timer >= SUNFLOWER_INTERVAL) {
                        p.timer -= SUNFLOWER_INTERVAL;
                        sun += 25;
                        setMessage("向日葵产出 +25 阳光");
                    }
                } else if (p.type == PlantType::Peashooter) {
                    // 只有当同一行右侧存在僵尸时才射击，避免浪费子弹
                    // 坚果墙不会进入这个分支：它只负责挡路
                    bool hasTarget = false;
                    for (const Zombie& z : zombies) {
                        if (z.hp > 0 && z.row == r && z.x > c) {
                            hasTarget = true;
                            break;
                        }
                    }

                    if (hasTarget) {
                        p.timer += dt;
                        if (p.timer >= SHOOT_INTERVAL) {
                            p.timer -= SHOOT_INTERVAL;
                            bullets.push_back(Bullet{r, c + 0.45});
                        }
                    } else {
                        // 没有目标时枪蓄力不清零，见到僵尸可以马上开第一枪
                        p.timer = min(p.timer, SHOOT_INTERVAL);
                    }
                }
            }
        }

        // 3) 子弹移动与命中判定（倒序遍历方便删除）
        for (size_t i = bullets.size(); i > 0; --i) {
            Bullet& b = bullets[i - 1];
            double oldX = b.x;
            b.x += BULLET_SPEED * dt;

            bool consumed = false;
            for (Zombie& z : zombies) {
                if (z.hp <= 0 || z.row != b.row) continue;

                // 用「上一帧位置 ~ 这一帧位置」的区间判断，防止高速子弹穿透
                if (oldX <= z.x + 0.25 && b.x >= z.x - 0.25) {
                    z.hp -= BULLET_DAMAGE;
                    if (z.hp <= 0) z.hp = -1;   // 标记为死亡，稍后统一移除
                    consumed = true;
                    break;
                }
            }

            // 子弹命中或飞出屏幕就删除
            if (consumed || b.x > COLS + 1.0) {
                bullets.erase(bullets.begin() + (i - 1));
            }
        }

        // 4) 移除死亡僵尸并计数
        for (size_t i = zombies.size(); i > 0; --i) {
            if (zombies[i - 1].hp <= 0) {
                zombies.erase(zombies.begin() + (i - 1));
                ++kills;
                setMessage("击退一只僵尸！");
            }
        }

        // 5) 生成新僵尸：击退越多，出场越快
        spawnTimer += dt;
        double spawnInterval = max(1.6, 3.6 - kills * 0.08);
        if (spawnTimer >= spawnInterval) {
            spawnTimer -= spawnInterval;
            Zombie z;
            z.row = rand() % ROWS;
            z.x = COLS + 0.4;                                   // 从右侧场外进入
            z.speed = ZOMBIE_BASE_SPEED * (0.9 + (double)rand() / RAND_MAX * 0.35);
            z.hp = ZOMBIE_HP;
            z.attackTimer = 0.0;
            zombies.push_back(z);
        }

        // 6) 僵尸移动 / 啃植物
        for (Zombie& z : zombies) {
            int c = static_cast<int>(floor(z.x));  // 僵尸当前所在列

            // 前方格子有植物，并且已经走到植物附近 -> 停下来啃
            if (c >= 0 && c < COLS && z.x <= c + 0.82 &&
                grid[z.row][c].type != PlantType::Empty) {

                z.x = c + 0.82;                    // 卡住在植物右侧
                z.attackTimer -= dt;
                if (z.attackTimer <= 0.0) {
                    z.attackTimer = CHEW_INTERVAL;
                    Plant& p = grid[z.row][c];
                    p.hp -= static_cast<int>(CHEW_DAMAGE);
                    if (p.hp <= 0) {
                        grid[z.row][c] = Plant{};  // 植物被吃掉
                        setMessage("一株植物被僵尸吃掉了！");
                    }
                }
            } else {
                // 没有阻挡就继续向左走
                z.x -= z.speed * dt;
            }
        }

        // 7) 胜负判定
        for (const Zombie& z : zombies) {
            if (z.x < 0.0) {           // 越过最左侧，进入房子
                running = false;
                won = false;
                return;
            }
        }
        if (kills >= WIN_KILLS && zombies.empty()) {
            running = false;
            won = true;
        }
    }

    // ---------- 绘制一帧 ----------
    void render() {
        gotoxy(0, 0);

        setColor(C_YELLOW);
        printLine("==================== 植物大战僵尸 · 控制台迷你版 ====================");

        setColor(C_WHITE);
        printLine(" 阳光: " + to_string(sun) +
                  "    击退: " + to_string(kills) + "/" + to_string(WIN_KILLS) +
                  "    时间: " + to_string(static_cast<int>(elapsed)) + " 秒");

        string sel = (selected == 1) ? "[1] 向日葵(50)"
                   : (selected == 2) ? "[2] 豌豆射手(100)"
                                     : "[3] 坚果墙(50)";
        printLine(" 当前选择: " + sel +
                  "    方向键/WASD 移动，空格/回车种植，P 暂停，ESC 退出");
        printLine("");

        // 列号
        setColor(C_WHITE);
        cout << "        ";
        for (int c = 0; c < COLS; ++c) cout << " " << (c + 1) << "  ";
        cout << '\n';

        // 草地：每个格子显示为 [字符]
        // S=向日葵  P=豌豆射手  N=坚果墙  Z=僵尸  o=豌豆  .=空地
        for (int r = 0; r < ROWS; ++r) {
            cout << "  ";
            setColor(C_RED);
            cout << "[家]";   // 左侧房子，僵尸走到这里就失败

            for (int c = 0; c < COLS; ++c) {
                bool isCursor = (r == curRow && c == curCol);
                char ch = '.';
                WORD attr = isCursor ? cellAttr(C_WHITE, true) : C_GRASS;

                // 植物
                if (grid[r][c].type == PlantType::Sunflower) {
                    ch = 'S';
                    attr = cellAttr(C_YELLOW, isCursor);
                } else if (grid[r][c].type == PlantType::Peashooter) {
                    ch = 'P';
                    attr = cellAttr(C_GREEN, isCursor);
                } else if (grid[r][c].type == PlantType::Wallnut) {
                    ch = 'N';
                    attr = cellAttr(C_BROWN, isCursor);
                }

                // 子弹覆盖显示
                for (const Bullet& b : bullets) {
                    if (b.row == r && static_cast<int>(floor(b.x)) == c) {
                        ch = 'o';
                        attr = cellAttr(C_CYAN, isCursor);
                        break;
                    }
                }

                // 僵尸覆盖显示（优先级最高）
                for (const Zombie& z : zombies) {
                    if (z.row == r && static_cast<int>(floor(z.x)) == c) {
                        ch = 'Z';
                        attr = cellAttr(C_RED, isCursor);
                        break;
                    }
                }

                setColor(attr);
                cout << '[' << ch << ']';
            }

            setColor(C_WHITE);
            cout << "  第" << (r + 1) << "行\n";
        }

        setColor(C_WHITE);
        printLine("");
        if (msgTimer > 0.0) printLine("  >> " + msg);
        else printLine("");

        if (paused) {
            setColor(C_YELLOW);
            printLine("  ********** 游戏已暂停，按 P 继续 **********");
            setColor(C_WHITE);
        } else {
            printLine("");
        }
    }
};

// ===================== 开始界面 =====================
void showStartScreen() {
    clearScreen();
    hideCursor();
    SetConsoleOutputCP(CP_UTF8);   // 让中文在不同系统下尽量正常显示

    setColor(C_YELLOW);
    printLine("  ############################################################");
    printLine("  #                                                          #");
    printLine("  #        植物大战僵尸  ·  控制台迷你版  (C++ 单文件)        #");
    printLine("  #                                                          #");
    printLine("  ############################################################");

    setColor(C_WHITE);
    printLine("");
    printLine("  玩法说明：");
    printLine("   1. 阳光会定期从天而降，向日葵也会每 5 秒产出 25 阳光。");
    printLine("   2. 按 1 选向日葵(50)，2 选豌豆射手(100)，3 选坚果墙(50，超耐啃)。");
    printLine("   3. 方向键 / WASD 移动光标，空格或回车在光标处种植。");
    printLine("   4. 豌豆射手自动攻击同一行的僵尸；僵尸会停下啃食植物。");
    printLine("   5. 僵尸走到最左侧就失败；击退 20 只僵尸即获得胜利。");
    printLine("");
    printLine("  快捷键：P 暂停/继续，ESC 退出。");
    printLine("");

    // 闪烁提示：按 Enter 开始
    auto start = chrono::steady_clock::now();
    while (true) {
        auto now = chrono::steady_clock::now();
        double t = chrono::duration<double>(now - start).count();
        gotoxy(0, 17);
        if (static_cast<int>(t * 2) % 2 == 0) setColor(C_GREEN);
        else setColor(C_GRASS);
        printLine("            >>>>>  按 ENTER 开始游戏  <<<<<");

        if (_kbhit()) {
            int ch = _getch();
            if (ch == '\r' || ch == '\n') break;
            if (ch == 27) std::exit(0);
        }
        Sleep(50);
    }
}

// ===================== 结束界面 =====================
void showEndScreen(const Game& game) {
    gotoxy(0, 20);

    if (game.won) {
        setColor(C_YELLOW);
        printLine("  **********************************************");
        printLine("  *                胜利！守住了房子！             *");
        printLine("  **********************************************");
    } else {
        setColor(C_RED);
        printLine("  **********************************************");
        printLine("  *          游戏失败！僵尸闯进了房子...         *");
        printLine("  **********************************************");
    }

    setColor(C_WHITE);
    printLine("  击退僵尸: " + to_string(game.kills) +
              "    存活时间: " + to_string(static_cast<int>(game.elapsed)) + " 秒");
    printLine("");
    printLine("  按 R 重新开始，按 ESC 退出。");

    while (true) {
        if (_kbhit()) {
            int ch = _getch();
            if (ch == 'r' || ch == 'R') return;
            if (ch == 27) std::exit(0);
        }
        Sleep(50);
    }
}

// ===================== 主函数 =====================
int main() {
    srand(static_cast<unsigned>(time(nullptr)));
    showStartScreen();

    while (true) {
        Game game;                                  // 每局重新构造，自动重置
        auto last = chrono::steady_clock::now();

        while (game.running) {
            auto now = chrono::steady_clock::now();
            double dt = chrono::duration<double>(now - last).count();
            last = now;

            // 限制单帧最大步长，防止切窗口回来后僵尸瞬间跳一大截
            if (dt > 0.05) dt = 0.05;

            game.handleInput();
            if (!game.paused) game.update(dt);
            game.render();

            this_thread::sleep_for(chrono::milliseconds(25)); // 约 40 FPS
        }

        showEndScreen(game);
        clearScreen();
    }

    return 0;
}
