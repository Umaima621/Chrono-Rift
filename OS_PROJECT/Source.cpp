
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

 
static const int WIN_W = 1280;
static const int WIN_H = 800;
static const int FPS = 60;

static const int INV_SLOTS = 20;

static const sf::Color C_BG{ 12,  12,  20 };
static const sf::Color C_PANEL{ 22,  22,  38 };
static const sf::Color C_BORDER{ 60,  80, 140 };
static const sf::Color C_ACCENT{ 100, 180, 255 };
static const sf::Color C_GOLD{ 220, 180,  60 };
static const sf::Color C_RED{ 220,  60,  60 };
static const sf::Color C_GREEN{ 60, 200,  80 };
static const sf::Color C_YELLOW{ 230, 210,  50 };
static const sf::Color C_PURPLE{ 160,  80, 220 };
static const sf::Color C_GREY{ 100, 100, 120 };
static const sf::Color C_WHITE{ 230, 230, 240 };
static const sf::Color C_STUN{ 200,  60, 200 };
static const sf::Color C_DARK{ 30,  30,  50 };
static const sf::Color C_SLOT_FREE{ 35,  35,  55 };
static const sf::Color C_SLOT_USED{ 55,  45,  90 };


struct Weapon {
    std::string name;
    int         slots;      
    int         damage;
    bool        isArtifact; 
};

static const std::vector<Weapon> WEAPON_DB = {
    {"Solar Core",    10, 95,  true },
    {"Lunar Blade",   10, 90,  true },
    {"Iron Halberd",   7, 55,  false},
    {"Venom Dagger",   4, 30,  false},
    {"Thunderstaff",   6, 50,  false},
    {"Obsidian Axe",   5, 45,  false},
    {"Frostbow",       6, 48,  false},
    {"Splinter Stick", 2, 12,  false},
};

// One slot entry in the primary inventory
struct InvSlot {
    int  weaponIdx; // index into WEAPON_DB, or -1 if empty
    int  partIdx;   // which part of a multi-slot weapon (0 = first slot)
};

struct Entity {
    std::string name;
    int         hp, maxHp;
    int         stamina, maxStamina;
    bool        alive;
    bool        stunned;
    bool        isPlayer;

    // Inventory (players only)
    InvSlot     inv[INV_SLOTS];
    std::vector<int> longStorage; // weapon indices

    // Animation state
    float       shakeTimer;
    float       shakeX;

    Entity() : hp(0), maxHp(0), stamina(0), maxStamina(0),
        alive(true), stunned(false), isPlayer(false),
        shakeTimer(0), shakeX(0) {
        for (auto& s : inv) s = { -1, 0 };
    }
};

struct ActionLog {
    struct Line { std::string text; sf::Color col; float alpha; };
    std::deque<Line> lines;
    static const int MAX = 10;

    void push(const std::string& t, sf::Color c = { 200,200,210 }) {
        lines.push_front({ t, c, 255.f });
        if ((int)lines.size() > MAX) lines.pop_back();
    }
};

static int findFreeSlot(const InvSlot inv[], int needed) {
    for (int i = 0; i <= INV_SLOTS - needed; i++) {
        bool ok = true;
        for (int j = 0; j < needed; j++)
            if (inv[i + j].weaponIdx != -1) { ok = false; break; }
        if (ok) return i;
    }
    return -1;
}

// Place weapon into inventory starting at 'start'
static void placeWeapon(InvSlot inv[], int start, int weaponIdx, int slots) {
    for (int i = 0; i < slots; i++)
        inv[start + i] = { weaponIdx, i };
}

// Remove a weapon that starts at slot 'start', return weapon index
static int removeWeapon(InvSlot inv[], int start) {
    int idx = inv[start].weaponIdx;
    if (idx < 0) return -1;
    int slots = WEAPON_DB[idx].slots;
    for (int i = 0; i < slots; i++) inv[start + i] = { -1, 0 };
    return idx;
}

// Try to add weapon; if no space, swap out weapons (fewest possible) to LTS
static bool addWeaponToInventory(Entity& e, int weaponIdx) {
    int needed = WEAPON_DB[weaponIdx].slots;
    int start = findFreeSlot(e.inv, needed);
    if (start != -1) {
        placeWeapon(e.inv, start, weaponIdx, needed);
        return true;
    }
    // Need to free space – swap out weapons one by one until enough
    int freed = 0;
    for (int i = 0; i < INV_SLOTS && freed < needed; i++) {
        if (e.inv[i].weaponIdx != -1 && e.inv[i].partIdx == 0) {
            int w = removeWeapon(e.inv, i);
            e.longStorage.push_back(w);
            freed += WEAPON_DB[w].slots;
        }
    }
    start = findFreeSlot(e.inv, needed);
    if (start != -1) { placeWeapon(e.inv, start, weaponIdx, needed); return true; }
    return false; // should not happen
}

enum class Screen { MENU, GAME, GAMEOVER };
enum class ActionMenu { ROOT, ATTACK, WEAPON, SWAPIN };

struct GameState {
    std::vector<Entity> players;
    std::vector<Entity> enemies;
    ActionLog           log;
    Screen              screen = Screen::MENU;
    int                 activePlayer = 0;   // whose turn
    bool                playerTurn = true;
    int                 enemiesKilled = 0;
    bool                showInventory = false;
    bool                showStorage = false;

    ActionMenu          actionMenu = ActionMenu::ROOT;
    int                 menuCursor = 0;
    int                 targetCursor = 0;   // enemy selection
    int                 weaponCursor = 0;   // weapon selection in inventory
    int                 storageCursor = 0;

    bool                gameOver = false;
    bool                playerWon = false;
};


static void drawRect(sf::RenderWindow& w, float x, float y,
    float W, float H, sf::Color fill,
    sf::Color border = sf::Color::Transparent,
    float borderThick = 0.f) {
    sf::RectangleShape r({ W, H });
    r.setPosition(x, y);
    r.setFillColor(fill);
    if (borderThick > 0.f) {
        r.setOutlineColor(border);
        r.setOutlineThickness(borderThick);
    }
    w.draw(r);
}

static void drawText(sf::RenderWindow& win, sf::Font& font,
    const std::string& s, float x, float y,
    unsigned sz, sf::Color col,
    bool bold = false) {
    sf::Text t(s, font, sz);
    t.setPosition(x, y);
    t.setFillColor(col);
    if (bold) t.setStyle(sf::Text::Bold);
    win.draw(t);
}

// Draw a labelled progress bar
static void drawBar(sf::RenderWindow& win, sf::Font& font,
    float x, float y, float W, float H,
    int val, int maxVal,
    sf::Color fillCol, sf::Color bgCol,
    const std::string& label, unsigned textSz = 12) {
    // Background
    drawRect(win, x, y, W, H, bgCol, C_BORDER, 1.f);
    // Fill
    float frac = (maxVal > 0) ? std::max(0.f, (float)val / maxVal) : 0.f;
    if (frac > 0.f) drawRect(win, x, y, W * frac, H, fillCol);
    // Label
    std::string lbl = label + " " + std::to_string(val) + "/" + std::to_string(maxVal);
    sf::Text t(lbl, font, textSz);
    t.setFillColor(C_WHITE);
    t.setPosition(x + 4, y + (H - textSz) / 2.f - 1);
    win.draw(t);
}

// Rounded-corner panel helper (approximated with rectangle + outline)
static void drawPanel(sf::RenderWindow& win, float x, float y,
    float W, float H,
    sf::Color fill = C_PANEL,
    sf::Color border = C_BORDER,
    float thick = 1.5f) {
    drawRect(win, x, y, W, H, fill, border, thick);
}

// Panel title bar
static void drawPanelTitle(sf::RenderWindow& win, sf::Font& font,
    float x, float y, float W,
    const std::string& title) {
    drawRect(win, x, y, W, 24, C_BORDER);
    drawText(win, font, title, x + 8, y + 4, 13, C_WHITE, true);
}


static void drawEntityCard(sf::RenderWindow& win, sf::Font& font,
    const Entity& e, float x, float y,
    float W, bool isActive, bool isEnemy) {
    float H = 100.f;
    sf::Color borderCol = isActive ? C_GOLD
        : isEnemy ? C_RED
        : C_BORDER;
    drawPanel(win, x + e.shakeX, y, W, H, C_PANEL, borderCol, isActive ? 2.f : 1.5f);

    // Glow behind active card
    if (isActive) {
        sf::RectangleShape glow({ W + 6, H + 6 });
        glow.setPosition(x + e.shakeX - 3, y - 3);
        glow.setFillColor(sf::Color::Transparent);
        glow.setOutlineColor({ 200, 160, 30, 80 });
        glow.setOutlineThickness(4.f);
        win.draw(glow);
    }

    // Name
    sf::Color nameCol = !e.alive ? C_GREY
        : isEnemy ? C_RED
        : isActive ? C_GOLD
        : C_ACCENT;
    std::string tag = isActive ? "► " : "  ";
    drawText(win, font, tag + e.name, x + e.shakeX + 8, y + 6, 14, nameCol, true);

    // Stunned badge
    if (e.stunned) {
        sf::RectangleShape badge({ 68, 16 });
        badge.setPosition(x + e.shakeX + W - 76, y + 6);
        badge.setFillColor(C_STUN);
        win.draw(badge);
        drawText(win, font, "STUNNED", x + e.shakeX + W - 72, y + 7, 11, C_WHITE, true);
    }

    if (!e.alive) {
        drawText(win, font, "DEFEATED", x + e.shakeX + W / 2 - 30, y + 38, 18, C_RED, true);
        return;
    }

    // HP bar
    drawBar(win, font, x + e.shakeX + 8, y + 30, W - 16, 16,
        e.hp, e.maxHp, C_GREEN, C_DARK, "HP", 11);

    // Stamina bar
    drawBar(win, font, x + e.shakeX + 8, y + 52, W - 16, 16,
        e.stamina, e.maxStamina, C_YELLOW, C_DARK, "SP", 11);

    // Tiny damage label
    if (isEnemy) {
        drawText(win, font, "DMG: varies", x + e.shakeX + 8, y + 76, 11, C_GREY);
    }
}


static void drawInventoryPanel(sf::RenderWindow& win, sf::Font& font,
    const Entity& player,
    int weaponCursor) {
    float px = 20, py = 150, PW = 380, PH = 480;
    drawPanel(win, px, py, PW, PH, { 15, 15, 30 }, C_GOLD, 2.f);
    drawPanelTitle(win, font, px, py, PW, "PRIMARY INVENTORY  (20 slots)");

    float slotW = (PW - 20) / 20.f;
    float slotH = 28.f;
    float sy = py + 34;

    // Draw slot bar
    for (int i = 0; i < INV_SLOTS; i++) {
        float sx = px + 10 + i * slotW;
        auto& s = player.inv[i];
        sf::Color bg = s.weaponIdx == -1 ? C_SLOT_FREE : C_SLOT_USED;
        drawRect(win, sx, sy, slotW - 1, slotH, bg, C_BORDER, 1.f);
        if (s.weaponIdx != -1 && s.partIdx == 0) {
            // Colour block per weapon
            static const sf::Color WCOLS[] = {
                {180,130,30},{100,100,200},{180,80,60},{60,160,120},
                {120,60,180},{200,100,40},{60,140,200},{140,140,60}
            };
            sf::Color wc = WCOLS[s.weaponIdx % 8];
            int slots = WEAPON_DB[s.weaponIdx].slots;
            drawRect(win, sx + 1, sy + 1, slotW * slots - 3, slotH - 2, wc);
            // Weapon name (clipped)
            sf::Text t(WEAPON_DB[s.weaponIdx].name, font, 9);
            t.setPosition(sx + 2, sy + 9);
            t.setFillColor(C_WHITE);
            win.draw(t);
        }
    }

    // Weapon list below
    float wy = sy + slotH + 16;
    drawText(win, font, "Weapons in inventory:", px + 10, wy, 12, C_ACCENT, true);
    wy += 18;

    // Collect unique first-slots
    std::vector<int> firstSlots;
    for (int i = 0; i < INV_SLOTS; i++)
        if (player.inv[i].weaponIdx != -1 && player.inv[i].partIdx == 0)
            firstSlots.push_back(i);

    for (int i = 0; i < (int)firstSlots.size(); i++) {
        int slot = firstSlots[i];
        int wi = player.inv[slot].weaponIdx;
        bool sel = (i == weaponCursor);
        sf::Color bg = sel ? C_ACCENT : C_DARK;
        sf::Color txt = sel ? C_DARK : C_WHITE;
        drawRect(win, px + 10, wy, PW - 20, 20, bg);
        char buf[80];
        snprintf(buf, sizeof(buf), "%s  (slots %d-%d, dmg %d)",
            WEAPON_DB[wi].name.c_str(),
            slot, slot + WEAPON_DB[wi].slots - 1,
            WEAPON_DB[wi].damage);
        drawText(win, font, buf, px + 14, wy + 2, 11, txt);
        if (WEAPON_DB[wi].isArtifact) {
            drawText(win, font, "★", px + PW - 36, wy + 2, 12, C_GOLD);
        }
        wy += 22;
    }

    if (firstSlots.empty())
        drawText(win, font, "(empty)", px + 10, wy, 12, C_GREY);
}


static void drawStoragePanel(sf::RenderWindow& win, sf::Font& font,
    const Entity& player, int storageCursor) {
    float px = 20, py = 150, PW = 380, PH = 360;
    drawPanel(win, px, py, PW, PH, { 15, 10, 25 }, C_PURPLE, 2.f);
    drawPanelTitle(win, font, px, py, PW, "LONG-TERM STORAGE  (Swap-In)");

    float wy = py + 36;
    if (player.longStorage.empty()) {
        drawText(win, font, "(no items in storage)", px + 12, wy, 12, C_GREY);
        return;
    }
    for (int i = 0; i < (int)player.longStorage.size(); i++) {
        int wi = player.longStorage[i];
        bool sel = (i == storageCursor);
        sf::Color bg = sel ? C_PURPLE : C_DARK;
        sf::Color txt = sel ? C_WHITE : C_WHITE;
        drawRect(win, px + 10, wy, PW - 20, 22, bg);
        char buf[80];
        snprintf(buf, sizeof(buf), "%s  (slots needed: %d, dmg %d)",
            WEAPON_DB[wi].name.c_str(),
            WEAPON_DB[wi].slots,
            WEAPON_DB[wi].damage);
        drawText(win, font, buf, px + 14, wy + 4, 11, txt);
        wy += 24;
    }
    drawText(win, font, "Press ENTER to Swap In selected weapon",
        px + 10, py + PH - 28, 11, C_ACCENT);
}


static const std::vector<std::string> ROOT_ACTIONS = {
    "Attack (Strike)",
    "Attack (Exhaust)",
    "Use Weapon",
    "Swap In",
    "Heal",
    "Skip"
};

static void drawActionMenu(sf::RenderWindow& win, sf::Font& font,
    const GameState& gs) {
    float px = WIN_W - 320.f, py = 180.f, PW = 300.f;

    if (gs.actionMenu == ActionMenu::ROOT) {
        float PH = 24.f + ROOT_ACTIONS.size() * 30.f + 12.f;
        drawPanel(win, px, py, PW, PH, C_PANEL, C_GOLD, 2.f);
        drawPanelTitle(win, font, px, py, PW, "ACTION");
        for (int i = 0; i < (int)ROOT_ACTIONS.size(); i++) {
            bool sel = (i == gs.menuCursor);
            sf::Color bg = sel ? C_GOLD : sf::Color::Transparent;
            sf::Color txt = sel ? C_DARK : C_WHITE;
            drawRect(win, px + 8, py + 28 + i * 30, PW - 16, 26, bg);
            drawText(win, font, (sel ? "▶ " : "  ") + ROOT_ACTIONS[i],
                px + 14, py + 32 + i * 30, 13, txt, sel);
        }
    }
    else if (gs.actionMenu == ActionMenu::ATTACK) {
        // Target selection
        std::vector<int> alive;
        for (int i = 0; i < (int)gs.enemies.size(); i++)
            if (gs.enemies[i].alive) alive.push_back(i);
        float PH = 24.f + alive.size() * 30.f + 12.f;
        drawPanel(win, px, py, PW, PH, C_PANEL, C_RED, 2.f);
        drawPanelTitle(win, font, px, py, PW, "SELECT TARGET");
        for (int j = 0; j < (int)alive.size(); j++) {
            int i = alive[j];
            bool sel = (j == gs.targetCursor);
            sf::Color bg = sel ? C_RED : sf::Color::Transparent;
            sf::Color txt = sel ? C_WHITE : C_WHITE;
            drawRect(win, px + 8, py + 28 + j * 30, PW - 16, 26, bg);
            char buf[64];
            snprintf(buf, sizeof(buf), "%s%s  HP:%d",
                sel ? "▶ " : "  ",
                gs.enemies[i].name.c_str(),
                gs.enemies[i].hp);
            drawText(win, font, buf, px + 14, py + 32 + j * 30, 13, txt, sel);
        }
    }
    else if (gs.actionMenu == ActionMenu::WEAPON) {
        // Weapon selection from inventory
        const Entity& p = gs.players[gs.activePlayer];
        std::vector<int> firstSlots;
        for (int i = 0; i < INV_SLOTS; i++)
            if (p.inv[i].weaponIdx != -1 && p.inv[i].partIdx == 0)
                firstSlots.push_back(i);

        float PH = 24.f + std::max(1, (int)firstSlots.size()) * 30.f + 12.f;
        drawPanel(win, px, py, PW, PH, C_PANEL, C_ACCENT, 2.f);
        drawPanelTitle(win, font, px, py, PW, "SELECT WEAPON");
        if (firstSlots.empty()) {
            drawText(win, font, "  (no weapons)", px + 14, py + 34, 13, C_GREY);
        }
        for (int j = 0; j < (int)firstSlots.size(); j++) {
            int wi = p.inv[firstSlots[j]].weaponIdx;
            bool sel = (j == gs.weaponCursor);
            sf::Color bg = sel ? C_ACCENT : sf::Color::Transparent;
            sf::Color txt = sel ? C_DARK : C_WHITE;
            drawRect(win, px + 8, py + 28 + j * 30, PW - 16, 26, bg);
            char buf[64];
            snprintf(buf, sizeof(buf), "%s%s (dmg %d)",
                sel ? "▶ " : "  ",
                WEAPON_DB[wi].name.c_str(), WEAPON_DB[wi].damage);
            drawText(win, font, buf, px + 14, py + 32 + j * 30, 13, txt, sel);
        }
    }
}


static void drawLogPanel(sf::RenderWindow& win, sf::Font& font,
    const ActionLog& log) {
    float px = 410, py = WIN_H - 180.f, PW = WIN_W - 420.f - 10.f, PH = 168.f;
    drawPanel(win, px, py, PW, PH, C_PANEL, C_BORDER, 1.5f);
    drawPanelTitle(win, font, px, py, PW, "BATTLE LOG");
    float ly = py + 30;
    for (int i = 0; i < (int)log.lines.size() && i < 8; i++) {
        sf::Color c = log.lines[i].col;
        c.a = (sf::Uint8)std::max(0.f, log.lines[i].alpha);
        drawText(win, font, log.lines[i].text, px + 10, ly, 12, c);
        ly += 16;
    }
}


static void drawHUD(sf::RenderWindow& win, sf::Font& font,
    const GameState& gs) {
    drawRect(win, 0, 0, WIN_W, 36, { 18, 18, 30 });

    // Title
    drawText(win, font, "CHRONO RIFT", 14, 8, 18, C_GOLD, true);

    // Kill counter
    char buf[64];
    snprintf(buf, sizeof(buf), "Enemies Killed: %d / 10", gs.enemiesKilled);
    drawText(win, font, buf, WIN_W / 2.f - 80, 10, 14, C_WHITE);

    // Turn indicator
    std::string turn = gs.playerTurn
        ? "TURN: " + gs.players[gs.activePlayer].name
        : "TURN: ENEMIES";
    sf::Color tc = gs.playerTurn ? C_GREEN : C_RED;
    drawText(win, font, turn, WIN_W - 260.f, 10, 14, tc, true);

    // Hotkey hints
    drawText(win, font, "[I] Inventory  [S] Storage  [Q] Quit",
        14, WIN_H - 20.f, 11, C_GREY);
}


static void drawGameOver(sf::RenderWindow& win, sf::Font& font, bool won) {
    drawRect(win, 0, 0, WIN_W, WIN_H, { 0, 0, 0, 180 });
    sf::Color c = won ? C_GOLD : C_RED;
    std::string msg = won ? "VICTORY!" : "DEFEAT...";
    
    sf::Text t(msg, font, 72);
    t.setFillColor(c);
    t.setStyle(sf::Text::Bold);
    sf::FloatRect r = t.getLocalBounds();
    t.setPosition((WIN_W - r.width) / 2.f, WIN_H / 2.f - 80);
    win.draw(t);

    std::string sub = won ? "All 10 enemies slain." : "Your party was wiped out.";
    drawText(win, font, sub, (WIN_W - 200) / 2.f, WIN_H / 2.f + 10, 18, C_WHITE);
    drawText(win, font, "Press Q to exit", (WIN_W - 120) / 2.f,
        WIN_H / 2.f + 50, 14, C_GREY);
}

static void drawMainMenu(sf::RenderWindow& win, sf::Font& font, int cursor) {
    drawRect(win, 0, 0, WIN_W, WIN_H, C_BG);
    // Title
    sf::Text t("CHRONO RIFT", font, 64);
    t.setFillColor(C_GOLD);
    t.setStyle(sf::Text::Bold);
    t.setPosition((WIN_W - t.getLocalBounds().width) / 2.f, 160);
    win.draw(t);
    drawText(win, font, "CS 2006 Operating Systems  –  Spring 2026",
        (WIN_W - 340.f) / 2.f, 240, 15, C_GREY);

    static const std::vector<std::string> OPTS = { "Start Game", "Quit" };
    for (int i = 0; i < (int)OPTS.size(); i++) {
        bool sel = (i == cursor);
        float bx = (WIN_W - 260.f) / 2.f, by = 320.f + i * 60;
        drawRect(win, bx, by, 260, 44, sel ? C_GOLD : C_PANEL, C_BORDER, 1.5f);
        sf::Color tc = sel ? C_DARK : C_WHITE;
        sf::Text bt(OPTS[i], font, 18);
        bt.setFillColor(tc);
        bt.setStyle(sf::Text::Bold);
        bt.setPosition(bx + (260 - bt.getLocalBounds().width) / 2.f, by + 10);
        win.draw(bt);
    }
}
static void initDemoState(GameState& gs) {
    gs.players.clear();
    gs.enemies.clear();
    gs.log.lines.clear();
    gs.enemiesKilled = 0;
    gs.activePlayer = 0;
    gs.playerTurn = true;
    gs.gameOver = false;
    gs.playerWon = false;
    gs.actionMenu = ActionMenu::ROOT;
    gs.menuCursor = 0;

    // 2 player characters
    {
        Entity p;
        p.name = "Warrior";
        p.hp = p.maxHp = 850;
        p.stamina = 60; p.maxStamina = 100;
        p.alive = true; p.isPlayer = true;
        // Give them a starting weapon
        addWeaponToInventory(p, 7); // Splinter Stick
        addWeaponToInventory(p, 3); // Venom Dagger
        gs.players.push_back(p);
    }
    {
        Entity p;
        p.name = "Mage";
        p.hp = p.maxHp = 620;
        p.stamina = 30; p.maxStamina = 100;
        p.alive = true; p.isPlayer = true;
        addWeaponToInventory(p, 4); // Thunderstaff
        gs.players.push_back(p);
    }

    // 3 enemies
    const char* enames[] = { "Goblin", "Orc Brute", "Shadow Mage" };
    for (int i = 0; i < 3; i++) {
        Entity e;
        e.name = enames[i];
        e.hp = e.maxHp = 100 + i * 30;
        e.stamina = 80 + i * 20; e.maxStamina = 150;
        e.alive = true; e.isPlayer = false;
        gs.enemies.push_back(e);
    }

    gs.log.push("A new battle begins!", C_GOLD);
    gs.log.push("Warrior and Mage face 3 enemies.", C_WHITE);
}

// ═══════════════════════════════════════════════════════════════
//  INPUT HANDLING (game screen)
// ═══════════════════════════════════════════════════════════════

static void handleGameInput(sf::Keyboard::Key key, GameState& gs) {
    if (gs.gameOver) return;

    Entity& player = gs.players[gs.activePlayer];

    // Toggle panels
    if (key == sf::Keyboard::I) {
        gs.showInventory = !gs.showInventory;
        gs.showStorage = false;
        return;
    }
    if (key == sf::Keyboard::S) {
        gs.showStorage = !gs.showStorage;
        gs.showInventory = false;
        return;
    }

    // Navigate menus
    if (key == sf::Keyboard::Up) {
        if (gs.actionMenu == ActionMenu::ROOT)   gs.menuCursor = (gs.menuCursor - 1 + ROOT_ACTIONS.size()) % ROOT_ACTIONS.size();
        else if (gs.actionMenu == ActionMenu::ATTACK)  gs.targetCursor = std::max(0, gs.targetCursor - 1);
        else if (gs.actionMenu == ActionMenu::WEAPON)  gs.weaponCursor = std::max(0, gs.weaponCursor - 1);
        else if (gs.actionMenu == ActionMenu::SWAPIN)  gs.storageCursor = std::max(0, gs.storageCursor - 1);
    }
    if (key == sf::Keyboard::Down) {
        if (gs.actionMenu == ActionMenu::ROOT)   gs.menuCursor = (gs.menuCursor + 1) % ROOT_ACTIONS.size();
        else if (gs.actionMenu == ActionMenu::ATTACK) {
            int alive = 0; for (auto& e : gs.enemies) if (e.alive) alive++;
            gs.targetCursor = std::min(gs.targetCursor + 1, alive - 1);
        }
        else if (gs.actionMenu == ActionMenu::WEAPON) {
            int cnt = 0;
            for (int i = 0; i < INV_SLOTS; i++) if (player.inv[i].weaponIdx != -1 && player.inv[i].partIdx == 0) cnt++;
            gs.weaponCursor = std::min(gs.weaponCursor + 1, cnt - 1);
        }
        else if (gs.actionMenu == ActionMenu::SWAPIN) {
            gs.storageCursor = std::min(gs.storageCursor + 1,
                (int)player.longStorage.size() - 1);
        }
    }

    if (key == sf::Keyboard::Escape) {
        gs.actionMenu = ActionMenu::ROOT;
        gs.menuCursor = 0;
        return;
    }

    // Confirm
    if (key == sf::Keyboard::Enter || key == sf::Keyboard::Return) {
        if (gs.actionMenu == ActionMenu::ROOT) {
            switch (gs.menuCursor) {
            case 0: 
            case 1: // Attack Exhaust
                gs.actionMenu = ActionMenu::ATTACK;
                gs.targetCursor = 0;
                break;
            case 2: // Use Weapon -> weapon select
                gs.actionMenu = ActionMenu::WEAPON;
                gs.weaponCursor = 0;
                break;
            case 3: // Swap In
                gs.actionMenu = ActionMenu::SWAPIN;
                gs.storageCursor = 0;
                gs.showStorage = true;
                break;
            case 4: { // Heal
                int heal = player.maxHp / 10;
                player.hp = std::min(player.maxHp, player.hp + heal);
                player.stamina = 0;
                player.shakeTimer = 0.2f;
                gs.log.push(player.name + " heals for " + std::to_string(heal) + " HP.", C_GREEN);
                // Advance turn
                gs.activePlayer = (gs.activePlayer + 1) % gs.players.size();
                gs.actionMenu = ActionMenu::ROOT;
                gs.menuCursor = 0;
                break;
            }
            case 5: // Skip
                player.stamina = player.maxStamina / 2;
                gs.log.push(player.name + " skips. Stamina set to 50%.", C_GREY);
                gs.activePlayer = (gs.activePlayer + 1) % gs.players.size();
                gs.actionMenu = ActionMenu::ROOT;
                gs.menuCursor = 0;
                break;
            }
        }
        else if (gs.actionMenu == ActionMenu::ATTACK) {
            // Find alive enemies in order
            std::vector<int> alive;
            for (int i = 0; i < (int)gs.enemies.size(); i++)
                if (gs.enemies[i].alive) alive.push_back(i);

            if (!alive.empty() && gs.targetCursor < (int)alive.size()) {
                Entity& target = gs.enemies[alive[gs.targetCursor]];
                int dmg = 10 + (player.maxHp % 10); // simplified

                if (gs.menuCursor == 0) { // Strike
                    target.hp = std::max(0, target.hp - dmg);
                    target.shakeTimer = 0.3f;
                    gs.log.push(player.name + " strikes " + target.name
                        + " for " + std::to_string(dmg) + " dmg!", C_RED);
                    if (target.hp <= 0) {
                        target.alive = false;
                        gs.enemiesKilled++;
                        gs.log.push(target.name + " is defeated!", C_GOLD);
                    }
                }
                else { // Exhaust
                    int sdmg = std::min(target.stamina, dmg);
                    target.stamina -= sdmg;
                    gs.log.push(player.name + " exhausts " + target.name
                        + " (-" + std::to_string(sdmg) + " stamina).", C_YELLOW);
                }
                player.stamina = 0;
            }
            gs.activePlayer = (gs.activePlayer + 1) % gs.players.size();
            gs.actionMenu = ActionMenu::ROOT;
            gs.menuCursor = 0;

            // Win check
            if (gs.enemiesKilled >= 10) {
                gs.gameOver = true; gs.playerWon = true;
                gs.log.push("All enemies slain – VICTORY!", C_GOLD);
            }
            // Respawn enemies for demo (in real game, new wave logic goes here)
            bool anyAlive = false;
            for (auto& e : gs.enemies) if (e.alive) { anyAlive = true; break; }
            if (!anyAlive) {
                for (auto& e : gs.enemies) {
                    e.alive = true; e.hp = e.maxHp; e.stamina = 0;
                }
                gs.log.push("A new wave of enemies appears!", C_RED);
            }
        }
        else if (gs.actionMenu == ActionMenu::WEAPON) {
            // Collect weapon first slots
            std::vector<int> firstSlots;
            for (int i = 0; i < INV_SLOTS; i++)
                if (player.inv[i].weaponIdx != -1 && player.inv[i].partIdx == 0)
                    firstSlots.push_back(i);

            std::vector<int> alive;
            for (int i = 0; i < (int)gs.enemies.size(); i++)
                if (gs.enemies[i].alive) alive.push_back(i);

            if (!firstSlots.empty() && !alive.empty()) {
                int wi = player.inv[firstSlots[gs.weaponCursor]].weaponIdx;
                int dmg = WEAPON_DB[wi].damage;
                Entity& target = gs.enemies[alive[0]]; // hits first alive enemy
                target.hp = std::max(0, target.hp - dmg);
                target.shakeTimer = 0.3f;
                gs.log.push(player.name + " uses " + WEAPON_DB[wi].name
                    + " on " + target.name + " for "
                    + std::to_string(dmg) + " dmg!", C_ACCENT);
                if (target.hp <= 0) {
                    target.alive = false; gs.enemiesKilled++;
                    gs.log.push(target.name + " is defeated!", C_GOLD);
                }
                player.stamina = 0;
            }
            gs.activePlayer = (gs.activePlayer + 1) % gs.players.size();
            gs.actionMenu = ActionMenu::ROOT;
            gs.menuCursor = 0;
        }
        else if (gs.actionMenu == ActionMenu::SWAPIN) {
            if (!player.longStorage.empty() &&
                gs.storageCursor < (int)player.longStorage.size()) {
                int wi = player.longStorage[gs.storageCursor];
                player.longStorage.erase(player.longStorage.begin() + gs.storageCursor);
                addWeaponToInventory(player, wi);
                player.stamina = 0;
                gs.log.push(player.name + " swaps in " + WEAPON_DB[wi].name
                    + ". Cannot use this turn.", C_PURPLE);
            }
            gs.activePlayer = (gs.activePlayer + 1) % gs.players.size();
            gs.actionMenu = ActionMenu::ROOT;
            gs.menuCursor = 0;
            gs.showStorage = false;
        }
    }

    bool anyAlivePlayer = false;
    for (auto& p : gs.players) if (p.alive) anyAlivePlayer = true;
    if (!anyAlivePlayer) {
        gs.gameOver = true; gs.playerWon = false;
    }
}


static void update(GameState& gs, float dt) {
    for (auto& p : gs.players) {
        if (p.shakeTimer > 0) {
            p.shakeTimer -= dt;
            p.shakeX = std::sin(p.shakeTimer * 80.f) * 4.f;
            if (p.shakeTimer <= 0) p.shakeX = 0;
        }
    }
    for (auto& e : gs.enemies) {
        if (e.shakeTimer > 0) {
            e.shakeTimer -= dt;
            e.shakeX = std::sin(e.shakeTimer * 80.f) * 4.f;
            if (e.shakeTimer <= 0) e.shakeX = 0;
        }
    }
    for (auto& l : gs.log.lines)
        if (l.alpha > 180.f) l.alpha -= 8.f * dt;
}

int main() {
    sf::RenderWindow window(
        sf::VideoMode(WIN_W, WIN_H),
        "Chrono Rift",
        sf::Style::Titlebar | sf::Style::Close);
    window.setFramerateLimit(FPS);

    sf::Font font;
    bool loaded = font.loadFromFile("C:/Users/HP/Desktop/Sem4 Lab/OS/Project_OS/OS_PROJECT/DejaVuSansMono-Bold.ttf");
    if (!loaded) loaded = font.loadFromFile("C:/Users/HP/Desktop/Sem4 Lab/OS/Project_OS/OS_PROJECT/LiberationMono-Bold.ttf");
    if (!loaded) loaded = font.loadFromFile("C:/Users/HP/Desktop/Sem4 Lab/OS/Project_OS/OS_PROJECT/FreeMonoBold.ttf");
    if (!loaded) {
        
    }

    GameState gs;
    int menuCursor = 0;
    gs.screen = Screen::MENU;

    sf::Clock clock;

    while (window.isOpen()) {
        float dt = clock.restart().asSeconds();

        sf::Event ev;
        while (window.pollEvent(ev)) {
            if (ev.type == sf::Event::Closed) window.close();

            if (ev.type == sf::Event::KeyPressed) {
                sf::Keyboard::Key k = ev.key.code;

                if (gs.screen == Screen::MENU) {
                    if (k == sf::Keyboard::Up)   menuCursor = (menuCursor - 1 + 2) % 2;
                    if (k == sf::Keyboard::Down)  menuCursor = (menuCursor + 1) % 2;
                    if (k == sf::Keyboard::Enter || k == sf::Keyboard::Return) {
                        if (menuCursor == 0) {
                            initDemoState(gs);
                            gs.screen = Screen::GAME;
                        }
                        else {
                            window.close();
                        }
                    }
                    if (k == sf::Keyboard::Q) window.close();
                }
                else if (gs.screen == Screen::GAME) {
                    if (k == sf::Keyboard::Q) window.close();
                    handleGameInput(k, gs);
                }
                else if (gs.screen == Screen::GAMEOVER) {
                    if (k == sf::Keyboard::Q) window.close();
                    if (k == sf::Keyboard::Enter || k == sf::Keyboard::Return) {
                        gs.screen = Screen::MENU;
                        menuCursor = 0;
                    }
                }
            }
        }

        if (gs.screen == Screen::GAME && gs.gameOver)
            gs.screen = Screen::GAMEOVER;

        update(gs, dt);

        window.clear(C_BG);

        if (gs.screen == Screen::MENU) {
            drawMainMenu(window, font, menuCursor);
        }
        else if (gs.screen == Screen::GAME) {
            for (int gy = 40; gy < WIN_H; gy += 40)
                drawRect(window, 0, gy, WIN_W, 1, { 25, 25, 40 });
            for (int gx = 0; gx < WIN_W; gx += 40)
                drawRect(window, gx, 40, 1, WIN_H - 40, { 25, 25, 40 });

            drawHUD(window, font, gs);

            float cx = 14, cy = 46;
            for (int i = 0; i < (int)gs.players.size(); i++) {
                bool active = (gs.playerTurn && i == gs.activePlayer);
                drawEntityCard(window, font, gs.players[i],
                    cx, cy, 390, active, false);
                cy += 112;
            }

            float ex = 418, ey = 46;
            for (int i = 0; i < (int)gs.enemies.size(); i++) {
                bool active = (!gs.playerTurn && i == gs.targetCursor);
                drawEntityCard(window, font, gs.enemies[i],
                    ex, ey, 340, active, true);
                ey += 112;
            }

            if (gs.showInventory)
                drawInventoryPanel(window, font,
                    gs.players[gs.activePlayer],
                    gs.weaponCursor);
            if (gs.showStorage)
                drawStoragePanel(window, font,
                    gs.players[gs.activePlayer],
                    gs.storageCursor);

            if (gs.playerTurn && !gs.gameOver)
                drawActionMenu(window, font, gs);

            drawLogPanel(window, font, gs.log);
        }
        else if (gs.screen == Screen::GAMEOVER) {
            for (int i = 0; i < (int)gs.players.size(); i++)
                drawEntityCard(window, font, gs.players[i],
                    14, 46 + i * 112, 390, false, false);
            for (int i = 0; i < (int)gs.enemies.size(); i++)
                drawEntityCard(window, font, gs.enemies[i],
                    418, 46 + i * 112, 340, false, true);
            drawGameOver(window, font, gs.playerWon);
        }

        window.display();
    }
    return 0;
}