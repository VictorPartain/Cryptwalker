#include <ncurses.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <queue>
#include <stack>
#include <algorithm>
#include <random>

// -------------------------------
// Layout / Modes
// -------------------------------

enum class UIMode {
    ROOM_VIEW,
    INVENTORY_VIEW
};

// -------------------------------
// RNG
// -------------------------------
std::mt19937 rng;

// -------------------------------
// Item / Weapon / Monster / Player Data
// -------------------------------

enum class ItemEffectType {
    HEAL,
    DAMAGE_BUFF,
    ONESHOT
};

enum class Rarity {
    COMMON,
    UNCOMMON,
    RARE,
    EPIC,
    LEGENDARY
};

struct Item {
    std::string name;
    ItemEffectType effectType;
    Rarity rarity;
    int magnitude;        // heal amount OR damage buff
    float oneShotChance;  // 0 if not ONESHOT
};

struct Weapon {
    std::string name;
    int minDamage;
    int maxDamage;
    float critChance;
    Rarity rarity;
};

struct Monster {
    std::string name;
    int hp;
    int maxHp;
    int attack;
    int xpReward;
    bool lifesteal = false;
    bool isBoss = false;
};

struct Room {
    int id;
    int depth;
    std::string name;
    std::string description;
    std::vector<int> neighbors;
    std::vector<Monster> monsters;

    // Loot on the ground
    std::vector<Item> lootItems;
    std::vector<Weapon> lootWeapons;
};

struct SkillNode {
    std::string name;
    std::vector<SkillNode*> children;
};

struct Skill {
    std::string name;
    int damage;
    std::string effect;
    bool lifesteal;
};

struct Player {
    std::string name = "CryptWalker";
    int hp = 100;
    int maxHp = 100;
    int baseAttack = 5;    // baseline added to skill damage
    int level = 1;
    int xp = 0;
    int skillLevel = 1;    // 1..5

    SkillNode* skillRoot = nullptr;

    std::vector<Item> inventory;   // consumables / misc
    std::vector<Weapon> weapons;   // equippable weapons (max 3)
    int equippedWeaponIndex = -1;  // index into weapons; -1 = fists

    int currentRoomId = 0;
};

// -------------------------------
// Global Logical State
// -------------------------------

std::unordered_map<int, Room> dungeon;
std::unordered_map<std::string, Monster> monsterTemplates;
std::unordered_map<int, Skill> skills;
std::stack<int> movementHistory;
std::queue<std::string> combatTurnQueue;
Player player;

const int DRACULA_ROOM_ID = 7;
const int MAX_WEAPONS = 3;
bool oneShotItemDropped = false; // at most one per run

// -------------------------------
// UI Game State
// -------------------------------

struct GameState {
    bool isDead = false;
    UIMode mode = UIMode::ROOM_VIEW;
    int selectedInventoryIndex = 0;

    std::vector<std::string> messageLog{
        "You descend into the crypt...",
        "A cold wind brushes past you.",
        "You hear something move in the dark.",
        "[C] Combat  [M] Room  [I] Inventory  [L] Loot  [E] Move  [W] Weapons  [Q] Quit"
    };
};

// Windows
WINDOW* statusWin = nullptr;
WINDOW* mapWin    = nullptr;
WINDOW* mainWin   = nullptr;
WINDOW* msgWin    = nullptr;

// -------------------------------
// Utility: Log helper
// -------------------------------

void addLog(GameState& state, const std::string& msg) {
    state.messageLog.push_back(msg);
    if (state.messageLog.size() > 200) {
        state.messageLog.erase(state.messageLog.begin(),
                               state.messageLog.begin() + 50);
    }
}

// -------------------------------
// Drawing helpers
// -------------------------------

void drawAsciiBorder(WINDOW* win, const std::string& title) {
    int h, w;
    getmaxyx(win, h, w);

    mvwaddch(win, 0,      0,      '+');
    mvwaddch(win, 0,      w - 1,  '+');
    mvwaddch(win, h - 1,  0,      '+');
    mvwaddch(win, h - 1,  w - 1,  '+');

    for (int x = 1; x < w - 1; ++x) {
        mvwaddch(win, 0,      x, '-');
        mvwaddch(win, h - 1,  x, '-');
    }

    for (int y = 1; y < h - 1; ++y) {
        mvwaddch(win, y,      0,     '|');
        mvwaddch(win, y,      w - 1, '|');
    }

    if (!title.empty() && w > 4) {
        mvwprintw(win, 0, 2, " %s ", title.c_str());
    }
}

std::string rarityToString(Rarity r) {
    switch (r) {
        case Rarity::COMMON:    return "Common";
        case Rarity::UNCOMMON:  return "Uncommon";
        case Rarity::RARE:      return "Rare";
        case Rarity::EPIC:      return "Epic";
        case Rarity::LEGENDARY: return "Legendary";
    }
    return "Unknown";
}

std::string effectTypeToString(ItemEffectType t) {
    switch (t) {
        case ItemEffectType::HEAL:        return "Heal";
        case ItemEffectType::DAMAGE_BUFF: return "Damage Buff";
        case ItemEffectType::ONESHOT:     return "Oneshot";
    }
    return "Unknown";
}

void drawStatusBar(WINDOW* win, const GameState& /*state*/, int width) {
    werase(win);
    wattron(win, A_REVERSE);

    std::string roomName = "(Unknown)";
    auto it = dungeon.find(player.currentRoomId);
    if (it != dungeon.end()) {
        roomName = it->second.name;
    }

    std::string weaponName = "Fists";
    if (player.equippedWeaponIndex >= 0 &&
        player.equippedWeaponIndex < (int)player.weapons.size()) {
        weaponName = player.weapons[player.equippedWeaponIndex].name;
    }

    std::string bar = " CryptWalker | ";
    bar += "Player: " + player.name;
    bar += "  HP: " + std::to_string(player.hp) + "/" + std::to_string(player.maxHp);
    bar += "  LVL: " + std::to_string(player.level);
    bar += "  XP: " + std::to_string(player.xp);
    bar += "  Weapon: " + weaponName;
    bar += "  Room: " + roomName;

    if ((int)bar.size() > width - 1) {
        bar = bar.substr(0, width - 1);
    }

    mvwprintw(win, 0, 0, "%s", bar.c_str());
    for (int i = (int)bar.size(); i < width - 1; ++i) {
        waddch(win, ' ');
    }
    wattroff(win, A_REVERSE);
    wrefresh(win);
}

// -------------------------------
// Map Window
// -------------------------------

void drawMapWindow(WINDOW* win, const GameState& /*state*/) {
    werase(win);
    drawAsciiBorder(win, " MAP ");

    int row = 1;
    mvwprintw(win, row++, 2, "Crypt Layout (Depth 0-4):");
    mvwprintw(win, row++, 2, "0: Entrance");
    mvwprintw(win, row++, 2, "1: First Fork");
    mvwprintw(win, row++, 2, "2: Second Fork");
    mvwprintw(win, row++, 2, "3: Final Approach");
    mvwprintw(win, row++, 2, "4: Count Dracula");

    row++;
    mvwprintw(win, row++, 2, "You are in:");
    auto it = dungeon.find(player.currentRoomId);
    if (it != dungeon.end()) {
        mvwprintw(win, row++, 2, "%s", it->second.name.c_str());
    } else {
        mvwprintw(win, row++, 2, "(Unknown)");
    }

    wrefresh(win);
}

// -------------------------------
// Room View
// -------------------------------

void drawRoomView(WINDOW* win, const GameState& /*state*/) {
    werase(win);
    drawAsciiBorder(win, " ROOM ");

    int row = 1;
    auto it = dungeon.find(player.currentRoomId);
    if (it != dungeon.end()) {
        Room& room = it->second;
        mvwprintw(win, row++, 2, "You are in: %s", room.name.c_str());
        mvwprintw(win, row++, 2, "%s", room.description.c_str());
        row++;
        if (!room.monsters.empty()) {
            mvwprintw(win, row++, 2, "Monsters present:");
            for (auto& m : room.monsters) {
                mvwprintw(win, row++, 4, "- %s (HP: %d/%d)",
                          m.name.c_str(), m.hp, m.maxHp);
            }
        } else {
            mvwprintw(win, row++, 2, "No monsters here.");
        }
        row++;
        if (!room.lootItems.empty() || !room.lootWeapons.empty()) {
            mvwprintw(win, row++, 2, "Loot glitters on the floor...");
        } else {
            mvwprintw(win, row++, 2, "No visible loot.");
        }
        row++;
        mvwprintw(win, row++, 2, "Exits:");
        if (room.neighbors.empty()) {
            mvwprintw(win, row++, 4, "(None)");
        } else {
            for (int nid : room.neighbors) {
                mvwprintw(win, row++, 4, "- %s", dungeon[nid].name.c_str());
            }
        }
    } else {
        mvwprintw(win, row++, 2, "You are in an unknown void.");
    }

    row++;
    mvwprintw(win, row++, 2, "[Controls]");
    mvwprintw(win, row++, 2, "  C - Combat (if monsters)");
    mvwprintw(win, row++, 2, "  I - Inventory (use items)");
    mvwprintw(win, row++, 2, "  L - Loot items/weapons");
    mvwprintw(win, row++, 2, "  E - Move to another room");
    mvwprintw(win, row++, 2, "  W - Manage weapons");
    mvwprintw(win, row++, 2, "  Q - Quit");

    wrefresh(win);
}

// -------------------------------
// Inventory View (read-only list, using 'I')
// -------------------------------

void drawInventoryView(WINDOW* win, const GameState& state) {
    werase(win);
    drawAsciiBorder(win, " INVENTORY ");

    int row = 1;
    mvwprintw(win, row++, 2, "Consumables / Misc:");

    if (player.inventory.empty()) {
        mvwprintw(win, row++, 4, "(Empty)");
    } else {
        for (int i = 0; i < (int)player.inventory.size(); ++i) {
            const Item& item = player.inventory[i];
            std::string line = item.name +
                " [" + rarityToString(item.rarity) + "] (" +
                effectTypeToString(item.effectType) + ")";
            if (i == state.selectedInventoryIndex) {
                wattron(win, A_REVERSE);
                mvwprintw(win, row++, 4, "> %s", line.c_str());
                wattroff(win, A_REVERSE);
            } else {
                mvwprintw(win, row++, 4, "  %s", line.c_str());
            }
        }
    }

    row++;
    mvwprintw(win, row++, 2,
              "Use 'U' to use selected item (out of combat).");
    mvwprintw(win, row++, 2,
              "Use 'W' to open weapon manager. 'M' for Room, 'Q' to Quit.");

    wrefresh(win);
}

// -------------------------------
// Message Log
// -------------------------------

void drawMessageLog(WINDOW* win, const GameState& state) {
    werase(win);
    drawAsciiBorder(win, " LOG ");

    int maxY, maxX;
    getmaxyx(win, maxY, maxX);

    int row = 1;
    int start = 0;
    if ((int)state.messageLog.size() > maxY - 2) {
        start = (int)state.messageLog.size() - (maxY - 2);
    }

    for (int i = start; i < (int)state.messageLog.size() && row < maxY - 1; ++i) {
        std::string msg = state.messageLog[i];
        if ((int)msg.size() > maxX - 3) {
            msg = msg.substr(0, maxX - 3);
        }
        mvwprintw(win, row++, 1, "%s", msg.c_str());
    }

    wrefresh(win);
}

// -------------------------------
// Death Screen
// -------------------------------

void showDeathScreen(GameState& state) {
    clear();
    refresh();

    int maxY, maxX;
    getmaxyx(stdscr, maxY, maxX);

    int winH = 13;
    int winW = 40;
    int startY = (maxY - winH) / 2;
    int startX = (maxX - winW) / 2;

    WINDOW* deathWin = newwin(winH, winW, startY, startX);
    werase(deathWin);
    drawAsciiBorder(deathWin, " DEATH ");

    mvwprintw(deathWin, 2,  (winW - 9) / 2, "YOU DIED");

    mvwprintw(deathWin, 4, 10, "     .---.");
    mvwprintw(deathWin, 5, 10, "    /     \\");
    mvwprintw(deathWin, 6, 10, "   |  X X  |");
    mvwprintw(deathWin, 7, 10, "   |   ^   |");
    mvwprintw(deathWin, 8, 10, "    \\ \\_/ /");
    mvwprintw(deathWin, 9, 10, "     `---'");

    mvwprintw(deathWin, 11, (winW - 24) / 2, "Press any key to exit");

    wrefresh(deathWin);
    getch();

    delwin(deathWin);
    state.isDead = true;
}

// -------------------------------
// Init / Layout
// -------------------------------

void initWindows(int termH, int termW) {
    int statusH = 1;
    int logH = 5;
    int centerH = termH - statusH - logH;
    if (centerH < 10) centerH = 10;

    int mapW = termW / 3;
    if (mapW < 20) mapW = 20;
    int mainW = termW - mapW;

    statusWin = newwin(statusH, termW, 0, 0);
    mapWin    = newwin(centerH, mapW, statusH, 0);
    mainWin   = newwin(centerH, mainW, statusH, mapW);
    msgWin    = newwin(logH, termW, statusH + centerH, 0);
}

void destroyWindows() {
    if (statusWin) delwin(statusWin);
    if (mapWin) delwin(mapWin);
    if (mainWin) delwin(mainWin);
    if (msgWin) delwin(msgWin);
}

// -------------------------------
// Skill Tree / Skills / XP
// -------------------------------

SkillNode* createSkillTree() {
    SkillNode* root = new SkillNode{"Adventurer", {}};
    SkillNode* warrior = new SkillNode{"Warrior", {}};
    SkillNode* mage = new SkillNode{"Mage", {}};

    warrior->children.push_back(new SkillNode{"Sword Mastery", {}});
    warrior->children.push_back(new SkillNode{"Shield Block", {}});

    mage->children.push_back(new SkillNode{"Fireball", {}});
    mage->children.push_back(new SkillNode{"Ice Shield", {}});

    root->children.push_back(warrior);
    root->children.push_back(mage);
    return root;
}

void initSkills() {
    skills[1] = {"Strike", 10, "", false};
    skills[2] = {"Cleave", 16, "A heavy sweeping blow.", false};
    skills[3] = {"Blood Slash", 22, "You drain some life.", true};
    skills[4] = {"Void Rend", 30, "Your strike tears armor.", false};
    skills[5] = {"Soul Splitter", 40, "A devastating soul-rending blow.", false};
}

void updateSkillLevel(GameState& state) {
    int oldLevel = player.skillLevel;
    int xp = player.xp;

    if      (xp >= 350) player.skillLevel = 5;
    else if (xp >= 220) player.skillLevel = 4;
    else if (xp >= 120) player.skillLevel = 3;
    else if (xp >= 50)  player.skillLevel = 2;
    else                player.skillLevel = 1;

    int newLevel = player.skillLevel;
    if (newLevel > oldLevel) {
        player.level++;
        std::string msg = "Your power surges... You learned " +
                          skills[newLevel].name + "!";
        addLog(state, msg);
        player.maxHp += 5;
        player.hp = std::min(player.hp + 5, player.maxHp);
        player.baseAttack += 1;
    }
}

void gainXP(GameState& state, int amount) {
    player.xp += amount;
    addLog(state, "You gain " + std::to_string(amount) + " XP.");
    updateSkillLevel(state);
}

// -------------------------------
// Weapon / Item RNG
// -------------------------------

int rollInt(int lo, int hi) {
    std::uniform_int_distribution<int> dist(lo, hi);
    return dist(rng);
}

float rollFloat(float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng);
}

Weapon generateRandomWeapon(int depth) {
    // Depth influences quality: 0=weak, 4=strong
    int rarityRoll = rollInt(1, 100);
    Rarity rarity;
    if      (rarityRoll <= 50) rarity = Rarity::COMMON;
    else if (rarityRoll <= 80) rarity = Rarity::UNCOMMON;
    else if (rarityRoll <= 93) rarity = Rarity::RARE;
    else if (rarityRoll <= 98) rarity = Rarity::EPIC;
    else                       rarity = Rarity::LEGENDARY;

    // Slightly bias higher rarities at deeper rooms
    if (depth >= 3 && rarityRoll > 60 && rarity != Rarity::LEGENDARY) {
        rarity = (Rarity)((int)rarity + 1); // bump up one tier max
        if ((int)rarity > (int)Rarity::LEGENDARY)
            rarity = Rarity::LEGENDARY;
    }

    Weapon w;
    w.rarity = rarity;
    w.critChance = 0.05f; // base

    // Names & stats by rarity
    if (rarity == Rarity::COMMON) {
        std::vector<std::string> names = {
            "Rusty Shortsword", "Cracked Mace", "Dull Dagger"
        };
        w.name = names[rollInt(0, (int)names.size() - 1)];
        w.minDamage = 1 + depth;
        w.maxDamage = 3 + depth;
        w.critChance = 0.05f;
    } else if (rarity == Rarity::UNCOMMON) {
        std::vector<std::string> names = {
            "Iron Longsword", "Bone Axe", "Grave Spear"
        };
        w.name = names[rollInt(0, (int)names.size() - 1)];
        w.minDamage = 2 + depth;
        w.maxDamage = 6 + depth;
        w.critChance = 0.08f;
    } else if (rarity == Rarity::RARE) {
        std::vector<std::string> names = {
            "Blood-Forged Axe", "Cryptblade", "Echoing Halberd"
        };
        w.name = names[rollInt(0, (int)names.size() - 1)];
        w.minDamage = 4 + depth;
        w.maxDamage = 9 + depth;
        w.critChance = 0.12f;
    } else if (rarity == Rarity::EPIC) {
        std::vector<std::string> names = {
            "Gloomfang Spear", "Soulrender Greatsword", "Nightglass Scythe"
        };
        w.name = names[rollInt(0, (int)names.size() - 1)];
        w.minDamage = 7 + depth;
        w.maxDamage = 13 + depth;
        w.critChance = 0.18f;
    } else { // LEGENDARY
        std::vector<std::string> names = {
            "Draculbane Relic", "Heartpiercer Claymore", "Cryptwalker Relic"
        };
        w.name = names[rollInt(0, (int)names.size() - 1)];
        w.minDamage = 10 + depth;
        w.maxDamage = 18 + depth;
        w.critChance = 0.25f;
    }

    return w;
}

Item generateRandomConsumable(int depth) {
    // Decide effect type with weighted chance (more healing)
    int roll = rollInt(1, 100);
    ItemEffectType effect;
    if (roll <= 70)       effect = ItemEffectType::HEAL;        // ↑ healing chance
    else if (roll <= 92)  effect = ItemEffectType::DAMAGE_BUFF;
    else                  effect = ItemEffectType::ONESHOT;

    // Rarity roll
    int rarityRoll = rollInt(1, 100);
    Rarity rarity;
    if      (rarityRoll <= 50) rarity = Rarity::COMMON;
    else if (rarityRoll <= 80) rarity = Rarity::UNCOMMON;
    else if (rarityRoll <= 93) rarity = Rarity::RARE;
    else if (rarityRoll <= 98) rarity = Rarity::EPIC;
    else                       rarity = Rarity::LEGENDARY;

    Item item;
    item.effectType = effect;
    item.rarity = rarity;
    item.oneShotChance = 0.0f;
    item.magnitude = 0;

    std::vector<std::string> healNames = {
        "Blood Vial", "Crypt Draught", "Pale Elixir", "Vitae Flask"
    };
    std::vector<std::string> dmgNames = {
        "Iron Charm", "Bone Amulet", "Sigil of Wrath", "Fang Necklace"
    };
    std::vector<std::string> killNames = {
        "Heartseeker Stake", "Hexed Dagger", "Soul Brand"
    };

    std::string rarityStr = rarityToString(rarity);
    std::string baseName;

    if (effect == ItemEffectType::ONESHOT) {
        // Only one oneshot item per run; also avoid early depths
        if (oneShotItemDropped || depth < 2) {
            effect = ItemEffectType::DAMAGE_BUFF;
            item.effectType = effect;
        } else {
            oneShotItemDropped = true;
        }
    }

    int rarityIndex = (int)rarity;

    if (effect == ItemEffectType::HEAL) {
        baseName = healNames[rollInt(0, (int)healNames.size() - 1)];
        // Option A: heal = base + rarity * step + depth * depth_step
        int magBase = 12;
        int magStep = 8;
        int depthStep = 3;
        item.magnitude = magBase + magStep * rarityIndex + depthStep * depth;
    } else if (effect == ItemEffectType::DAMAGE_BUFF) {
        baseName = dmgNames[rollInt(0, (int)dmgNames.size() - 1)];
        int magBase = 2;
        int magStep = 1;
        item.magnitude = magBase + magStep * rarityIndex;
    } else if (effect == ItemEffectType::ONESHOT) {
        baseName = killNames[rollInt(0, (int)killNames.size() - 1)];
        float baseChance = 0.05f;
        float step = 0.04f;
        item.oneShotChance = baseChance + step * rarityIndex; // up to ~0.21
        item.magnitude = 18; // fallback damage on failure
    }

    item.name = rarityStr + " " + baseName;
    return item;
}

void generateLootForRoom(Room& room, bool isBoss = false) {
    int depth = room.depth;

    if (isBoss) {
        // Guaranteed powerful oneshot + epic/legendary weapon
        Item stake;
        stake.name = "Legendary Heartseeker Stake";
        stake.effectType = ItemEffectType::ONESHOT;
        stake.rarity = Rarity::LEGENDARY;
        stake.oneShotChance = 0.35f;
        stake.magnitude = 40;
        room.lootItems.push_back(stake);
        oneShotItemDropped = true;

        Weapon w = generateRandomWeapon(depth);
        if ((int)w.rarity < (int)Rarity::EPIC) {
            w.rarity = Rarity::EPIC;
        }
        room.lootWeapons.push_back(w);
        return;
    }

    // Consumables: 1-3 per room (was 0-2)
    int consumableCount = rollInt(1, 3);
    for (int i = 0; i < consumableCount; ++i) {
        room.lootItems.push_back(generateRandomConsumable(depth));
    }

    // Weapons (slightly more likely deeper)
    int weaponChance = 20 + depth * 10; // %
    if (rollInt(1, 100) <= weaponChance) {
        room.lootWeapons.push_back(generateRandomWeapon(depth));
    }
}

// -------------------------------
// Monster Templates / Dungeon Setup
// -------------------------------

void setupMonsterTemplates() {
    monsterTemplates["Goblin"] = Monster{"Goblin", 35, 35, 7, 15, false, false};
    monsterTemplates["Skeleton"] = Monster{"Skeleton", 45, 45, 8, 20, false, false};
    monsterTemplates["Slime"] = Monster{"Slime", 25, 25, 5, 10, false, false};
    monsterTemplates["Vampire Spawn"] = Monster{"Vampire Spawn", 60, 60, 10, 30, true, false};
    monsterTemplates["Gargoyle"] = Monster{"Gargoyle", 80, 80, 12, 35, false, false};
    monsterTemplates["Count Dracula"] = Monster{"Count Dracula", 300, 300, 20, 100, true, true};
}

// 8 rooms, depth 0..4
void setupDungeon() {
    dungeon.clear();
    oneShotItemDropped = false;

    Room r0;
    r0.id = 0;
    r0.depth = 0;
    r0.name = "Crypt Entrance";
    r0.description = "A stone archway leads into a long, suffocating corridor.";
    r0.neighbors = {1, 2};
    generateLootForRoom(r0, false);

    Room r1;
    r1.id = 1;
    r1.depth = 1;
    r1.name = "Echoing Antechamber";
    r1.description = "Whispers coil around broken statues.";
    r1.neighbors = {3, 4};
    r1.monsters.push_back(monsterTemplates["Goblin"]);
    r1.monsters.push_back(monsterTemplates["Slime"]);
    generateLootForRoom(r1, false);

    Room r2;
    r2.id = 2;
    r2.depth = 1;
    r2.name = "Damp Ossuary";
    r2.description = "Stacks of bones slump against damp walls.";
    r2.neighbors = {3, 4};
    r2.monsters.push_back(monsterTemplates["Skeleton"]);
    generateLootForRoom(r2, false);

    Room r3;
    r3.id = 3;
    r3.depth = 2;
    r3.name = "Blood-Stained Gallery";
    r3.description = "Paintings of nobles stare with hollow eyes.";
    r3.neighbors = {5, 6};
    r3.monsters.push_back(monsterTemplates["Vampire Spawn"]);
    generateLootForRoom(r3, false);

    Room r4;
    r4.id = 4;
    r4.depth = 2;
    r4.name = "Collapsed Hall";
    r4.description = "Rubble and broken coffins litter the passage.";
    r4.neighbors = {5, 6};
    r4.monsters.push_back(monsterTemplates["Skeleton"]);
    r4.monsters.push_back(monsterTemplates["Slime"]);
    generateLootForRoom(r4, false);

    Room r5;
    r5.id = 5;
    r5.depth = 3;
    r5.name = "Gargoyle Watch";
    r5.description = "Stone eyes watch every step.";
    r5.neighbors = {7};
    r5.monsters.push_back(monsterTemplates["Gargoyle"]);
    generateLootForRoom(r5, false);

    Room r6;
    r6.id = 6;
    r6.depth = 3;
    r6.name = "Crimson Chapel";
    r6.description = "A forgotten altar soaked in old blood.";
    r6.neighbors = {7};
    r6.monsters.push_back(monsterTemplates["Vampire Spawn"]);
    generateLootForRoom(r6, false);

    Room r7;
    r7.id = 7;
    r7.depth = 4;
    r7.name = "Dracula's Throne";
    r7.description = "Count Dracula waits upon a throne of bone and velvet.";
    r7.neighbors = {};
    r7.monsters.push_back(monsterTemplates["Count Dracula"]);
    generateLootForRoom(r7, true);

    dungeon[r0.id] = r0;
    dungeon[r1.id] = r1;
    dungeon[r2.id] = r2;
    dungeon[r3.id] = r3;
    dungeon[r4.id] = r4;
    dungeon[r5.id] = r5;
    dungeon[r6.id] = r6;
    dungeon[r7.id] = r7;
}

// -------------------------------
// Movement & Loot Menus
// -------------------------------

void moveToRoomMenu(GameState& state, int termW) {
    auto it = dungeon.find(player.currentRoomId);
    if (it == dungeon.end()) {
        addLog(state, "You are nowhere. You cannot move.");
        return;
    }
    Room& room = it->second;
    if (room.neighbors.empty()) {
        addLog(state, "There is nowhere further to go.");
        return;
    }

    int selected = 0;
    bool choosing = true;

    while (choosing) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);
        drawMessageLog(msgWin, state);

        werase(mainWin);
        drawAsciiBorder(mainWin, " CHOOSE DOOR ");

        int row = 1;
        mvwprintw(mainWin, row++, 2, "You stand before several doors...");
        row++;

        for (int i = 0; i < (int)room.neighbors.size(); ++i) {
            int rid = room.neighbors[i];
            std::string line = dungeon[rid].name;
            if (i == selected) {
                wattron(mainWin, A_REVERSE);
                mvwprintw(mainWin, row++, 4, "> %s", line.c_str());
                wattroff(mainWin, A_REVERSE);
            } else {
                mvwprintw(mainWin, row++, 4, "  %s", line.c_str());
            }
        }

        row++;
        mvwprintw(mainWin, row++, 2, "UP/DOWN: choose door   ENTER: go   ESC: cancel");
        wrefresh(mainWin);

        int ch = getch();
        if (ch == KEY_UP) {
            selected--;
            if (selected < 0) selected = (int)room.neighbors.size() - 1;
        } else if (ch == KEY_DOWN) {
            selected++;
            if (selected >= (int)room.neighbors.size())
                selected = 0;
        } else if (ch == 27) { // ESC
            choosing = false;
        } else if (ch == '\n' || ch == KEY_ENTER) {
            int nextId = room.neighbors[selected];
            movementHistory.push(player.currentRoomId);
            player.currentRoomId = nextId;
            addLog(state, "You pass through the door into " + dungeon[nextId].name + ".");
            choosing = false;
        }
    }
}

// Forward declare weapon pickup helper (needs player/weapons)
bool handleWeaponPickup(const Weapon& newWeapon, GameState& state, int termW);

void lootMenu(GameState& state, int termW) {
    auto it = dungeon.find(player.currentRoomId);
    if (it == dungeon.end()) {
        addLog(state, "You cannot find the floor...");
        return;
    }
    Room& room = it->second;

    if (room.lootItems.empty() && room.lootWeapons.empty()) {
        addLog(state, "There is nothing to pick up.");
        return;
    }

    int selected = 0;
    bool choosing = true;

    while (choosing && (!room.lootItems.empty() || !room.lootWeapons.empty())) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);
        drawMessageLog(msgWin, state);

        werase(mainWin);
        drawAsciiBorder(mainWin, " LOOT ");

        int row = 1;
        mvwprintw(mainWin, row++, 2, "Items and weapons on the ground:");

        int total = (int)room.lootItems.size() + (int)room.lootWeapons.size();
        for (int i = 0; i < total; ++i) {
            std::string line;
            if (i < (int)room.lootItems.size()) {
                Item& itItem = room.lootItems[i];
                line = "[Item] " + itItem.name +
                       " [" + rarityToString(itItem.rarity) + "] (" +
                       effectTypeToString(itItem.effectType) + ")";
            } else {
                int wi = i - (int)room.lootItems.size();
                Weapon& w = room.lootWeapons[wi];
                line = "[Weap] " + w.name +
                       " [" + rarityToString(w.rarity) + "] (" +
                       std::to_string(w.minDamage) + "-" +
                       std::to_string(w.maxDamage) + " dmg, crit " +
                       std::to_string((int)(w.critChance * 100)) + "%%)";
            }

            if (i == selected) {
                wattron(mainWin, A_REVERSE);
                mvwprintw(mainWin, row++, 4, "> %s", line.c_str());
                wattroff(mainWin, A_REVERSE);
            } else {
                mvwprintw(mainWin, row++, 4, "  %s", line.c_str());
            }
        }

        row++;
        mvwprintw(mainWin, row++, 2,
                  "UP/DOWN: choose   ENTER: pick up   ESC: stop looting");

        wrefresh(mainWin);

        int ch = getch();
        int totalEntries = (int)room.lootItems.size() + (int)room.lootWeapons.size();
        if (totalEntries == 0) break;

        if (ch == KEY_UP) {
            selected--;
            if (selected < 0) selected = totalEntries - 1;
        } else if (ch == KEY_DOWN) {
            selected++;
            if (selected >= totalEntries) selected = 0;
        } else if (ch == 27) { // ESC
            choosing = false;
        } else if (ch == '\n' || ch == KEY_ENTER) {
            if (selected < (int)room.lootItems.size()) {
                Item item = room.lootItems[selected];
                player.inventory.push_back(item);
                addLog(state, "You pick up: " + item.name);
                room.lootItems.erase(room.lootItems.begin() + selected);
            } else {
                int wi = selected - (int)room.lootItems.size();
                Weapon w = room.lootWeapons[wi];
                bool picked = handleWeaponPickup(w, state, termW);
                if (picked) {
                    room.lootWeapons.erase(room.lootWeapons.begin() + wi);
                }
            }

            totalEntries = (int)room.lootItems.size() + (int)room.lootWeapons.size();
            if (totalEntries == 0) choosing = false;
            else if (selected >= totalEntries) selected = totalEntries - 1;
        }
    }
}

// -------------------------------
// Weapon Management
// -------------------------------

bool chooseAndEquipWeapon(GameState& state, int termW) {
    if (player.weapons.empty()) {
        addLog(state, "You have no weapons to equip.");
        return false;
    }

    int selected = (player.equippedWeaponIndex >= 0 &&
                    player.equippedWeaponIndex < (int)player.weapons.size())
                       ? player.equippedWeaponIndex
                       : 0;
    bool choosing = true;
    bool changed = false;

    while (choosing) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);
        drawMessageLog(msgWin, state);

        werase(mainWin);
        drawAsciiBorder(mainWin, " WEAPONS ");

        int row = 1;

        mvwprintw(mainWin, row++, 2, "Equipped:");
        if (player.equippedWeaponIndex >= 0 &&
            player.equippedWeaponIndex < (int)player.weapons.size()) {
            Weapon& ew = player.weapons[player.equippedWeaponIndex];
            mvwprintw(mainWin, row++, 4, "%s [%s] (%d-%d dmg, %d%% crit)",
                      ew.name.c_str(), rarityToString(ew.rarity).c_str(),
                      ew.minDamage, ew.maxDamage,
                      (int)(ew.critChance * 100));
        } else {
            mvwprintw(mainWin, row++, 4, "Fists (0-1 dmg, 0%% crit)");
        }

        row++;
        mvwprintw(mainWin, row++, 2, "Carried Weapons:");

        for (int i = 0; i < (int)player.weapons.size(); ++i) {
            Weapon& w = player.weapons[i];
            std::string marker = (i == player.equippedWeaponIndex) ? "(Equipped) " : "";
            std::string line = marker + w.name +
                               " [" + rarityToString(w.rarity) + "] (" +
                               std::to_string(w.minDamage) + "-" +
                               std::to_string(w.maxDamage) + " dmg, " +
                               std::to_string((int)(w.critChance * 100)) + "%% crit)";
            if (i == selected) {
                wattron(mainWin, A_REVERSE);
                mvwprintw(mainWin, row++, 4, "> %s", line.c_str());
                wattroff(mainWin, A_REVERSE);
            } else {
                mvwprintw(mainWin, row++, 4, "  %s", line.c_str());
            }
        }

        row++;
        mvwprintw(mainWin, row++, 2,
                  "UP/DOWN: select   E: equip   D: drop   ESC: cancel");
        wrefresh(mainWin);

        int ch = getch();
        if (ch == KEY_UP) {
            selected--;
            if (selected < 0) selected = (int)player.weapons.size() - 1;
        } else if (ch == KEY_DOWN) {
            selected++;
            if (selected >= (int)player.weapons.size())
                selected = 0;
        } else if (ch == 'e' || ch == 'E') {
            if (!player.weapons.empty()) {
                player.equippedWeaponIndex = selected;
                addLog(state, "You equip " + player.weapons[selected].name + ".");
                changed = true;
            }
        } else if (ch == 'd' || ch == 'D') {
            if (!player.weapons.empty()) {
                std::string dropped = player.weapons[selected].name;
                bool wasEquipped = (selected == player.equippedWeaponIndex);
                player.weapons.erase(player.weapons.begin() + selected);
                addLog(state, "You drop " + dropped + ".");
                if (player.weapons.empty()) {
                    player.equippedWeaponIndex = -1;
                } else {
                    if (wasEquipped) {
                        player.equippedWeaponIndex = 0;
                    } else if (selected < player.equippedWeaponIndex) {
                        player.equippedWeaponIndex--;
                    }
                }
                if (selected >= (int)player.weapons.size())
                    selected = (int)player.weapons.size() - 1;
                if (selected < 0) selected = 0;
            }
        } else if (ch == 27) { // ESC
            choosing = false;
        }
    }

    return changed;
}

bool handleWeaponPickup(const Weapon& newWeapon, GameState& state, int termW) {
    if ((int)player.weapons.size() < MAX_WEAPONS) {
        player.weapons.push_back(newWeapon);
        addLog(state, "You take the weapon: " + newWeapon.name);
        if (player.equippedWeaponIndex == -1)
            player.equippedWeaponIndex = (int)player.weapons.size() - 1;
        return true;
    }

    // Weapons full -> choose what to drop
    bool choosing = true;
    int selected = 0;
    bool tookNew = false;

    while (choosing) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);
        drawMessageLog(msgWin, state);

        werase(mainWin);
        drawAsciiBorder(mainWin, " WEAPON SLOTS FULL ");

        int row = 1;
        mvwprintw(mainWin, row++, 2, "Your weapon slots are full (max %d).", MAX_WEAPONS);
        mvwprintw(mainWin, row++, 2, "New weapon: %s [%s] (%d-%d dmg, %d%% crit)",
                  newWeapon.name.c_str(),
                  rarityToString(newWeapon.rarity).c_str(),
                  newWeapon.minDamage, newWeapon.maxDamage,
                  (int)(newWeapon.critChance * 100));
        row++;

        mvwprintw(mainWin, row++, 2, "Choose a weapon to discard, or leave the new one:");

        for (int i = 0; i < (int)player.weapons.size(); ++i) {
            Weapon& w = player.weapons[i];
            std::string marker = (i == player.equippedWeaponIndex) ? "(Equipped) " : "";
            std::string line = marker + w.name +
                               " [" + rarityToString(w.rarity) + "] (" +
                               std::to_string(w.minDamage) + "-" +
                               std::to_string(w.maxDamage) + " dmg, " +
                               std::to_string((int)(w.critChance * 100)) + "%% crit)";
            if (i == selected) {
                wattron(mainWin, A_REVERSE);
                mvwprintw(mainWin, row++, 4, "> %s", line.c_str());
                wattroff(mainWin, A_REVERSE);
            } else {
                mvwprintw(mainWin, row++, 4, "  %s", line.c_str());
            }
        }

        row++;
        mvwprintw(mainWin, row++, 2,
                  "UP/DOWN: select drop target   ENTER: swap   ESC: keep old weapons");

        wrefresh(mainWin);

        int ch = getch();
        if (ch == KEY_UP) {
            selected--;
            if (selected < 0) selected = (int)player.weapons.size() - 1;
        } else if (ch == KEY_DOWN) {
            selected++;
            if (selected >= (int)player.weapons.size())
                selected = 0;
        } else if (ch == 27) { // ESC: don't take new weapon
            choosing = false;
        } else if (ch == '\n' || ch == KEY_ENTER) {
            std::string dropped = player.weapons[selected].name;
            bool wasEquipped = (selected == player.equippedWeaponIndex);
            player.weapons.erase(player.weapons.begin() + selected);
            player.weapons.push_back(newWeapon);
            addLog(state, "You drop " + dropped + " and take " + newWeapon.name + ".");
            // adjust equipped index
            if (wasEquipped) {
                player.equippedWeaponIndex = (int)player.weapons.size() - 1;
            } else if (selected < player.equippedWeaponIndex) {
                player.equippedWeaponIndex--;
            }
            tookNew = true;
            choosing = false;
        }
    }

    return tookNew;
}

// -------------------------------
// Item Use Helpers (outside combat)
// -------------------------------

void useItemOutsideCombat(GameState& state, int /*termW*/) {
    if (player.inventory.empty()) {
        addLog(state, "You have no items to use.");
        return;
    }
    int idx = state.selectedInventoryIndex;
    if (idx < 0 || idx >= (int)player.inventory.size())
        idx = 0;

    Item& item = player.inventory[idx];

    if (item.effectType == ItemEffectType::HEAL) {
        int before = player.hp;
        player.hp = std::min(player.hp + item.magnitude, player.maxHp);
        int healed = player.hp - before;
        addLog(state, "You use " + item.name + " and recover " +
                      std::to_string(healed) + " HP.");
        player.inventory.erase(player.inventory.begin() + idx);
        if (state.selectedInventoryIndex >= (int)player.inventory.size())
            state.selectedInventoryIndex = (int)player.inventory.size() - 1;
    } else if (item.effectType == ItemEffectType::DAMAGE_BUFF) {
        player.baseAttack += item.magnitude;
        addLog(state, "You invoke " + item.name +
                      ", your attacks grow stronger.");
        player.inventory.erase(player.inventory.begin() + idx);
        if (state.selectedInventoryIndex >= (int)player.inventory.size())
            state.selectedInventoryIndex = (int)player.inventory.size() - 1;
    } else if (item.effectType == ItemEffectType::ONESHOT) {
        addLog(state, "There is nothing to slay with " + item.name + " right now.");
    }
}

// -------------------------------
// Combat Helpers
// -------------------------------

int chooseMonsterTarget(GameState& state, Room& room, int termW) {
    if (room.monsters.empty()) return -1;
    int selected = 0;
    bool choosing = true;

    while (choosing) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);
        drawMessageLog(msgWin, state);

        werase(mainWin);
        drawAsciiBorder(mainWin, " CHOOSE TARGET ");
        int row = 1;
        mvwprintw(mainWin, row++, 2, "Choose a target:");

        for (int i = 0; i < (int)room.monsters.size(); ++i) {
            Monster& m = room.monsters[i];
            std::string line = m.name + " (HP: " +
                std::to_string(m.hp) + "/" + std::to_string(m.maxHp) + ")";
            if (i == selected) {
                wattron(mainWin, A_REVERSE);
                mvwprintw(mainWin, row++, 4, "> %s", line.c_str());
                wattroff(mainWin, A_REVERSE);
            } else {
                mvwprintw(mainWin, row++, 4, "  %s", line.c_str());
            }
        }
        row++;
        mvwprintw(mainWin, row++, 2, "UP/DOWN: select   ENTER: confirm   ESC: cancel");
        wrefresh(mainWin);

        int ch = getch();
        if (ch == KEY_UP) {
            selected--;
            if (selected < 0) selected = (int)room.monsters.size() - 1;
        } else if (ch == KEY_DOWN) {
            selected++;
            if (selected >= (int)room.monsters.size()) selected = 0;
        } else if (ch == 27) {
            return -1;
        } else if (ch == '\n' || ch == KEY_ENTER) {
            return selected;
        }
    }

    return -1;
}

int chooseInventoryItem(GameState& state, int termW, bool combatContext) {
    if (player.inventory.empty()) return -1;
    int selected = 0;
    bool choosing = true;

    while (choosing) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);
        drawMessageLog(msgWin, state);

        werase(mainWin);
        drawAsciiBorder(mainWin, " INVENTORY ");
        int row = 1;
        mvwprintw(mainWin, row++, 2, "Select an item:");

        for (int i = 0; i < (int)player.inventory.size(); ++i) {
            Item& it = player.inventory[i];
            std::string line = it.name +
                " [" + rarityToString(it.rarity) + "] (" +
                effectTypeToString(it.effectType) + ")";
            if (i == selected) {
                wattron(mainWin, A_REVERSE);
                mvwprintw(mainWin, row++, 4, "> %s", line.c_str());
                wattroff(mainWin, A_REVERSE);
            } else {
                mvwprintw(mainWin, row++, 4, "  %s", line.c_str());
            }
        }
        row++;
        mvwprintw(mainWin, row++, 2,
                  "UP/DOWN: select   ENTER: choose   ESC: cancel");
        if (combatContext) {
            mvwprintw(mainWin, row++, 2, "(Using item will consume your turn)");
        }

        wrefresh(mainWin);

        int ch = getch();
        if (ch == KEY_UP) {
            selected--;
            if (selected < 0) selected = (int)player.inventory.size() - 1;
        } else if (ch == KEY_DOWN) {
            selected++;
            if (selected >= (int)player.inventory.size())
                selected = 0;
        } else if (ch == 27) {
            return -1;
        } else if (ch == '\n' || ch == KEY_ENTER) {
            return selected;
        }
    }

    return -1;
}

int rollWeaponDamage(const Weapon* wPtr) {
    if (!wPtr) {
        return rollInt(0, 1); // fists
    }
    const Weapon& w = *wPtr;
    return rollInt(w.minDamage, w.maxDamage);
}

// -------------------------------
// Combat System (Menu-based)
// -------------------------------

void startCombatMenu(GameState& state, int termW) {
    auto it = dungeon.find(player.currentRoomId);
    if (it == dungeon.end()) {
        addLog(state, "There is nothing here to fight.");
        return;
    }
    Room& room = it->second;
    if (room.monsters.empty()) {
        addLog(state, "No monsters to fight in this room.");
        return;
    }

    while (!combatTurnQueue.empty()) combatTurnQueue.pop();
    combatTurnQueue.push("Player");
    for (size_t i = 0; i < room.monsters.size(); ++i) {
        combatTurnQueue.push("Monster" + std::to_string(i));
    }

    addLog(state, "Combat begins!");

    bool inCombat = true;
    int actionSelected = 0; // 0: Attack, 1: Use Item, 2: View Inventory, 3: Equip Weapon, 4: Run

    const int NUM_ACTIONS = 5;
    const char* actionLabels[NUM_ACTIONS] = {
        "Attack",
        "Use Item",
        "View Inventory",
        "Equip Weapon",
        "Run"
    };

    while (inCombat && !state.isDead && player.hp > 0 && !room.monsters.empty()) {
        if (combatTurnQueue.empty()) {
            combatTurnQueue.push("Player");
            for (size_t i = 0; i < room.monsters.size(); ++i) {
                combatTurnQueue.push("Monster" + std::to_string(i));
            }
        }

        std::string actor = combatTurnQueue.front();
        combatTurnQueue.pop();

        if (actor == "Player") {
            bool acted = false;
            while (!acted && inCombat && !state.isDead && player.hp > 0) {
                drawStatusBar(statusWin, state, termW);
                drawMapWindow(mapWin, state);
                drawMessageLog(msgWin, state);

                werase(mainWin);
                drawAsciiBorder(mainWin, " COMBAT ");

                int row = 1;
                mvwprintw(mainWin, row++, 2, "Enemies:");
                for (auto& m : room.monsters) {
                    mvwprintw(mainWin, row++, 4, "- %s (HP: %d/%d)",
                              m.name.c_str(), m.hp, m.maxHp);
                }
                row++;
                Skill &sk = skills[player.skillLevel];

                Weapon* wPtr = nullptr;
                if (player.equippedWeaponIndex >= 0 &&
                    player.equippedWeaponIndex < (int)player.weapons.size()) {
                    wPtr = &player.weapons[player.equippedWeaponIndex];
                }

                int weaponMin = wPtr ? wPtr->minDamage : 0;
                int weaponMax = wPtr ? wPtr->maxDamage : 1;
                float weaponCrit = wPtr ? wPtr->critChance : 0.0f;

                mvwprintw(mainWin, row++, 2, "Current Skill: %s (Base DMG: %d + ATK %d)",
                          sk.name.c_str(), sk.damage, player.baseAttack);
                mvwprintw(mainWin, row++, 2, "Weapon: %s (%d-%d dmg, %d%% crit)",
                          wPtr ? wPtr->name.c_str() : "Fists",
                          weaponMin, weaponMax,
                          (int)(weaponCrit * 100));
                if (!sk.effect.empty()) {
                    mvwprintw(mainWin, row++, 2, "Effect: %s", sk.effect.c_str());
                }
                row++;
                mvwprintw(mainWin, row++, 2, "What will you do?");

                for (int i = 0; i < NUM_ACTIONS; ++i) {
                    if (i == actionSelected) {
                        wattron(mainWin, A_REVERSE);
                        mvwprintw(mainWin, row++, 4, "> %s", actionLabels[i]);
                        wattroff(mainWin, A_REVERSE);
                    } else {
                        mvwprintw(mainWin, row++, 4, "  %s", actionLabels[i]);
                    }
                }

                row++;
                mvwprintw(mainWin, row++, 2,
                          "UP/DOWN: select action   ENTER: confirm");
                mvwprintw(mainWin, row++, 2,
                          "(Equipping or using an item will consume your turn)");

                wrefresh(mainWin);

                int ch = getch();
                if (ch == KEY_UP) {
                    actionSelected--;
                    if (actionSelected < 0) actionSelected = NUM_ACTIONS - 1;
                } else if (ch == KEY_DOWN) {
                    actionSelected++;
                    if (actionSelected >= NUM_ACTIONS) actionSelected = 0;
                } else if (ch == '\n' || ch == KEY_ENTER) {
                    if (actionSelected == 0) {
                        // Attack
                        if (room.monsters.empty()) {
                            addLog(state, "No enemies to attack.");
                            acted = true;
                        } else {
                            int targetIndex = chooseMonsterTarget(state, room, termW);
                            if (targetIndex == -1 || targetIndex >= (int)room.monsters.size()) {
                                // cancelled
                            } else {
                                Monster& target = room.monsters[targetIndex];

                                Weapon* wPtr2 = nullptr;
                                if (player.equippedWeaponIndex >= 0 &&
                                    player.equippedWeaponIndex < (int)player.weapons.size()) {
                                    wPtr2 = &player.weapons[player.equippedWeaponIndex];
                                }

                                int wdmg = rollWeaponDamage(wPtr2);
                                int totalDamage = skills[player.skillLevel].damage +
                                                  player.baseAttack + wdmg;
                                bool critHit = false;
                                if (wPtr2) {
                                    float r = rollFloat(0.0f, 1.0f);
                                    if (r < wPtr2->critChance) {
                                        totalDamage *= 2;
                                        critHit = true;
                                    }
                                }

                                target.hp -= totalDamage;
                                std::string msg = "You use " + skills[player.skillLevel].name +
                                                  " on " + target.name +
                                                  " for " + std::to_string(totalDamage) + " damage!";
                                if (critHit) {
                                    msg += " (CRITICAL!)";
                                }
                                addLog(state, msg);

                                if (skills[player.skillLevel].lifesteal) {
                                    int heal = totalDamage / 3;
                                    player.hp = std::min(player.hp + heal, player.maxHp);
                                    addLog(state, "You siphon " + std::to_string(heal) + " HP.");
                                }

                                if (target.hp <= 0) {
                                    addLog(state, target.name + " is defeated!");
                                    gainXP(state, target.xpReward);
                                    room.monsters.erase(room.monsters.begin() + targetIndex);
                                }

                                acted = true;
                            }
                        }
                    } else if (actionSelected == 1) {
                        // Use Item (HEAL / BUFF / ONESHOT w/target)
                        if (player.inventory.empty()) {
                            addLog(state, "You have no items to use.");
                            acted = true;
                        } else {
                            int idx = chooseInventoryItem(state, termW, true);
                            if (idx == -1 || idx >= (int)player.inventory.size()) {
                                // cancelled
                            } else {
                                Item item = player.inventory[idx];
                                if (item.effectType == ItemEffectType::HEAL) {
                                    int before = player.hp;
                                    player.hp = std::min(player.hp + item.magnitude, player.maxHp);
                                    int healed = player.hp - before;
                                    addLog(state, "You drink " + item.name +
                                                  " and recover " +
                                                  std::to_string(healed) + " HP.");
                                    player.inventory.erase(player.inventory.begin() + idx);
                                    acted = true;
                                } else if (item.effectType == ItemEffectType::DAMAGE_BUFF) {
                                    player.baseAttack += item.magnitude;
                                    addLog(state, "You channel the power of " + item.name +
                                                  ", increasing your attack!");
                                    player.inventory.erase(player.inventory.begin() + idx);
                                    acted = true;
                                } else if (item.effectType == ItemEffectType::ONESHOT) {
                                    if (room.monsters.empty()) {
                                        addLog(state, "No targets for " + item.name + ".");
                                        player.inventory.erase(player.inventory.begin() + idx);
                                        acted = true;
                                    } else {
                                        int tIndex = chooseMonsterTarget(state, room, termW);
                                        if (tIndex == -1 ||
                                            tIndex >= (int)room.monsters.size()) {
                                            // cancelled
                                        } else {
                                            Monster& target = room.monsters[tIndex];
                                            float roll = rollFloat(0.0f, 1.0f);

                                            // SPECIAL RULE: always kill Dracula if chosen
                                            bool forceKill = (target.name == "Count Dracula");

                                            if (forceKill || roll < item.oneShotChance) {
                                                addLog(state, item.name +
                                                       " strikes true and slays " + target.name + "!");
                                                gainXP(state, target.xpReward);
                                                room.monsters.erase(room.monsters.begin() + tIndex);
                                            } else {
                                                target.hp -= item.magnitude;
                                                addLog(state, item.name +
                                                       " fails to one-shot, but deals " +
                                                       std::to_string(item.magnitude) +
                                                       " damage to " + target.name + ".");
                                                if (target.hp <= 0) {
                                                    addLog(state, target.name + " is destroyed!");
                                                    gainXP(state, target.xpReward);
                                                    room.monsters.erase(room.monsters.begin() + tIndex);
                                                }
                                            }
                                            player.inventory.erase(player.inventory.begin() + idx);
                                            acted = true;
                                        }
                                    }
                                }
                            }
                        }
                    } else if (actionSelected == 2) {
                        // View Inventory (NO turn cost)
                        (void)chooseInventoryItem(state, termW, false);
                        // acted stays false
                    } else if (actionSelected == 3) {
                        // Equip Weapon (costs your turn)
                        bool changed = chooseAndEquipWeapon(state, termW);
                        if (changed) {
                            acted = true; // costs turn by your design choice (B)
                        } else {
                            // if player cancels, no turn is consumed
                        }
                    } else if (actionSelected == 4) {
                        // Run
                        if (player.currentRoomId == DRACULA_ROOM_ID) {
                            addLog(state, "Count Dracula blocks your escape!");
                            acted = true; // but you lose the turn
                        } else {
                            addLog(state, "You flee the combat!");
                            if (!movementHistory.empty()) {
                                int prev = movementHistory.top();
                                movementHistory.pop();
                                player.currentRoomId = prev;
                                addLog(state, "You retreat to " + dungeon[prev].name + ".");
                            }
                            inCombat = false;
                            acted = true;
                        }
                    }
                }
            }

            if (!inCombat || state.isDead || player.hp <= 0 || room.monsters.empty()) {
                // Don't re-enqueue player
            } else {
                combatTurnQueue.push("Player");
            }

        } else { // Monster turn
            if (room.monsters.empty()) continue;
            if (actor.rfind("Monster", 0) == 0) {
                int idx = std::stoi(actor.substr(7));
                if (idx < 0 || idx >= (int)room.monsters.size()) {
                    // This monster might have died already
                } else {
                    Monster& m = room.monsters[idx];

                    // Dracula healing each turn
                    if (m.name == "Count Dracula") {
                        int healAmt = rollInt(10, 20);
                        int before = m.hp;
                        m.hp = std::min(m.hp + healAmt, m.maxHp);
                        int actualHeal = m.hp - before;
                        if (actualHeal > 0) {
                            addLog(state, "Dracula drinks from the shadows and heals " +
                                          std::to_string(actualHeal) + " HP.");
                        }
                    }

                    int damage = m.attack;
                    player.hp -= damage;
                    addLog(state, m.name + " strikes you for " +
                                   std::to_string(damage) + " damage!");

                    if (m.lifesteal) {
                        int heal = damage / 2;
                        int before = m.hp;
                        m.hp = std::min(m.hp + heal, m.maxHp);
                        int actualHeal = m.hp - before;
                        if (actualHeal > 0) {
                            addLog(state, m.name + " drinks your blood and heals " +
                                          std::to_string(actualHeal) + " HP.");
                        }
                    }

                    if (player.hp <= 0) {
                        addLog(state, "You collapse in the crypt...");
                        showDeathScreen(state);
                        inCombat = false;
                    } else {
                        combatTurnQueue.push(actor);
                    }
                }
            }
        }
    }

    if (!state.isDead && player.hp > 0 && room.monsters.empty()) {
        addLog(state, "You survived the battle!");
    }
}

// -------------------------------
// Main Loop
// -------------------------------

int main() {
    // Seed RNG
    std::random_device rd;
    rng.seed(rd());

    GameState state;

    setupMonsterTemplates();
    setupDungeon();
    player.skillRoot = createSkillTree();
    initSkills();
    player.currentRoomId = 0;

    // Starting gear:
    Weapon starterSword;
    starterSword.name = "Sword of Trials";
    starterSword.rarity = Rarity::RARE;
    starterSword.minDamage = 3;
    starterSword.maxDamage = 7;
    starterSword.critChance = 0.10f;
    player.weapons.push_back(starterSword);
    player.equippedWeaponIndex = 0;

    player.inventory.push_back(Item{
        "Minor Health Potion", ItemEffectType::HEAL, Rarity::COMMON, 20, 0.0f
    });

    // ncurses init
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);

    if (has_colors()) {
        start_color();
    }

    int termH, termW;
    getmaxyx(stdscr, termH, termW);
    initWindows(termH, termW);

    bool running = true;

    while (running && !state.isDead) {
        drawStatusBar(statusWin, state, termW);
        drawMapWindow(mapWin, state);

        switch (state.mode) {
            case UIMode::ROOM_VIEW:
                drawRoomView(mainWin, state);
                break;
            case UIMode::INVENTORY_VIEW:
                drawInventoryView(mainWin, state);
                break;
        }

        drawMessageLog(msgWin, state);

        int ch = getch();
        switch (ch) {
            case 'q':
            case 'Q':
                running = false;
                break;
            case 'm':
            case 'M':
                state.mode = UIMode::ROOM_VIEW;
                break;
            case 'c':
            case 'C':
                startCombatMenu(state, termW);
                state.mode = UIMode::ROOM_VIEW;
                break;
            case 'i':
            case 'I':
                state.mode = UIMode::INVENTORY_VIEW;
                break;
            case 'l':
            case 'L':
                lootMenu(state, termW);
                state.mode = UIMode::ROOM_VIEW;
                break;
            case 'e':
            case 'E':
                moveToRoomMenu(state, termW);
                state.mode = UIMode::ROOM_VIEW;
                break;
            case 'w':
            case 'W':
                // Weapon manager (out of combat, free)
                chooseAndEquipWeapon(state, termW);
                state.mode = UIMode::ROOM_VIEW;
                break;
            case 'u':
            case 'U':
                // Use selected inventory item OUTSIDE combat
                if (state.mode == UIMode::INVENTORY_VIEW) {
                    useItemOutsideCombat(state, termW);
                }
                break;
            case KEY_UP:
                if (state.mode == UIMode::INVENTORY_VIEW &&
                    !player.inventory.empty()) {
                    state.selectedInventoryIndex--;
                    if (state.selectedInventoryIndex < 0)
                        state.selectedInventoryIndex =
                            (int)player.inventory.size() - 1;
                }
                break;
            case KEY_DOWN:
                if (state.mode == UIMode::INVENTORY_VIEW &&
                    !player.inventory.empty()) {
                    state.selectedInventoryIndex++;
                    if (state.selectedInventoryIndex >=
                        (int)player.inventory.size())
                        state.selectedInventoryIndex = 0;
                }
                break;
            default:
                break;
        }
    }

    destroyWindows();
    endwin();

    return 0;
}
