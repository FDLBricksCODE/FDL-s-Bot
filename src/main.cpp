#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <gdr/gdr.hpp>
#include <fstream>
#include <filesystem>

using namespace geode::prelude;
namespace fs = std::filesystem;

enum class BotMode {
    Idle,
    Recording,
    Playing
};

struct BotReplay : gdr::Replay<BotReplay, gdr::Input<>> {
    BotReplay() : Replay("GDR2Bot", 1) {}
};

struct BotState {
    BotMode mode = BotMode::Idle;
    BotReplay replay;
    uint64_t currentTick = 0;
    size_t playbackIndex = 0;
    bool ignoringBotInput = false;

    // Stores tick index for practice checkpoints
    std::vector<uint64_t> checkpointTicks;

    fs::path getMacroDir() {
        auto dir = Mod::get()->getSaveDir() / "macros";
        if (!fs::exists(dir)) {
            fs::create_directories(dir);
        }
        return dir;
    }

    fs::path getLevelMacroPath(GJGameLevel* level) {
        std::string safeName = level ? std::string(level->m_levelName) : "level";
        for (char& c : safeName) {
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') {
                c = '_';
            }
        }
        int id = level ? level->m_levelID.value() : 0;
        return getMacroDir() / fmt::format("{}_{}.gdr2", safeName, id);
    }

    void resetAttempt(GJGameLevel* level) {
        currentTick = 0;
        playbackIndex = 0;

        if (mode == BotMode::Recording) {
            replay = BotReplay();
            replay.framerate = 240.0;
            replay.gameVersion = 22081;
            if (level) {
                replay.levelInfo.id = level->m_levelID.value();
                replay.levelInfo.name = level->m_levelName;
                replay.platformer = level->isPlatformer();
            }
            checkpointTicks.clear();
        }
    }

    bool saveToFile(const fs::path& path) {
        replay.duration = static_cast<float>(currentTick / replay.framerate);
        auto res = replay.exportData();
        if (!res) {
            return false;
        }
        std::ofstream out(path, std::ios::binary);
        if (!out.is_open()) {
            return false;
        }
        auto& bytes = res.unwrap();
        out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return true;
    }

    bool loadFromFile(const fs::path& path) {
        if (!fs::exists(path)) {
            return false;
        }
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) {
            return false;
        }
        std::vector<uint8_t> bytes(
            (std::istreambuf_iterator<char>(in)),
            std::istreambuf_iterator<char>()
        );
        auto res = BotReplay::importData(bytes);
        if (!res) {
            return false;
        }
        replay = std::move(res.unwrap());
        playbackIndex = 0;
        return true;
    }
};

static BotState g_bot;

// Hook physics steps and input handling in GJBaseGameLayer
class $modify(BotBaseGameLayer, GJBaseGameLayer) {
    void processCommands(float dt) {
        if (g_bot.mode == BotMode::Playing) {
            while (g_bot.playbackIndex < g_bot.replay.inputs.size() &&
                   g_bot.replay.inputs[g_bot.playbackIndex].frame <= g_bot.currentTick) {
                const auto& inp = g_bot.replay.inputs[g_bot.playbackIndex];
                g_bot.ignoringBotInput = true;
                this->handleButton(
                    inp.down,
                    static_cast<int>(inp.button),
                    !inp.player2
                );
                g_bot.ignoringBotInput = false;
                g_bot.playbackIndex++;
            }
        }

        GJBaseGameLayer::processCommands(dt);

        if (g_bot.mode != BotMode::Idle) {
            g_bot.currentTick++;
        }
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_bot.mode == BotMode::Playing && !g_bot.ignoringBotInput) {
            // Block manual inputs from desyncing playback
            return;
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);

        if (g_bot.mode == BotMode::Recording && !g_bot.ignoringBotInput) {
            gdr::Input<> inp;
            inp.frame = g_bot.currentTick;
            inp.button = static_cast<uint8_t>(button);
            inp.player2 = !isPlayer1;
            inp.down = down;
            g_bot.replay.inputs.push_back(inp);
        }
    }
};

// Hook PlayLayer for attempt resets and practice checkpoints
class $modify(BotPlayLayer, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        g_bot.resetAttempt(m_level);
    }

    CheckpointObject* createCheckpoint() {
        auto cp = PlayLayer::createCheckpoint();
        if (cp && g_bot.mode == BotMode::Recording) {
            g_bot.checkpointTicks.push_back(g_bot.currentTick);
        }
        return cp;
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        PlayLayer::loadFromCheckpoint(cp);
        if (g_bot.mode == BotMode::Recording && !g_bot.checkpointTicks.empty()) {
            uint64_t restoreTick = g_bot.checkpointTicks.back();
            g_bot.currentTick = restoreTick;

            // Remove any inputs recorded after the checkpoint
            while (!g_bot.replay.inputs.empty() &&
                   g_bot.replay.inputs.back().frame >= restoreTick) {
                g_bot.replay.inputs.pop_back();
            }
        }
    }

    void removeLastCheckpoint() {
        PlayLayer::removeLastCheckpoint();
        if (!g_bot.checkpointTicks.empty()) {
            g_bot.checkpointTicks.pop_back();
        }
    }
};

// Add Bot Controls to PauseLayer
class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({ winSize.width / 2.f, 34.f });
        menu->setID("gdr2-bot-menu"_spr);

        auto makeBtn = [this](const char* text, SEL_MenuHandler cb, ccColor3B color) {
            auto spr = ButtonSprite::create(text, "goldFont.fnt", "GJ_button_01.png", 0.65f);
            spr->setColor(color);
            return CCMenuItemSpriteExtra::create(spr, this, cb);
        };

        auto recBtn = makeBtn(
            g_bot.mode == BotMode::Recording ? "Stop Rec" : "Record",
            menu_selector(BotPauseLayer::onToggleRecord),
            g_bot.mode == BotMode::Recording ? ccColor3B{255, 90, 90} : ccColor3B{255, 255, 255}
        );

        auto playBtn = makeBtn(
            g_bot.mode == BotMode::Playing ? "Stop Play" : "Play",
            menu_selector(BotPauseLayer::onTogglePlay),
            g_bot.mode == BotMode::Playing ? ccColor3B{90, 255, 120} : ccColor3B{255, 255, 255}
        );

        auto saveBtn = makeBtn("Save .gdr2", menu_selector(BotPauseLayer::onSaveMacro), {255, 255, 255});
        auto loadBtn = makeBtn("Load .gdr2", menu_selector(BotPauseLayer::onLoadMacro), {255, 255, 255});

        menu->addChild(recBtn);
        menu->addChild(playBtn);
        menu->addChild(saveBtn);
        menu->addChild(loadBtn);
        menu->alignItemsHorizontallyWithPadding(8.f);

        this->addChild(menu);
    }

    void onToggleRecord(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;

        if (g_bot.mode == BotMode::Recording) {
            g_bot.mode = BotMode::Idle;
            Notification::create("Stopped Recording", NotificationIcon::Info, 1.2f)->show();
        } else {
            g_bot.mode = BotMode::Recording;
            g_bot.resetAttempt(pl->m_level);
            Notification::create("Recording GDR2 (Restart to start from 0)", NotificationIcon::Success, 1.5f)->show();
        }
    }

    void onTogglePlay(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;

        if (g_bot.mode == BotMode::Playing) {
            g_bot.mode = BotMode::Idle;
            Notification::create("Stopped Playback", NotificationIcon::Info, 1.2f)->show();
        } else {
            if (g_bot.replay.inputs.empty()) {
                Notification::create("No macro loaded or recorded!", NotificationIcon::Error, 1.5f)->show();
                return;
            }
            g_bot.mode = BotMode::Playing;
            g_bot.playbackIndex = 0;
            Notification::create("Playback Armed (Restart level)", NotificationIcon::Success, 1.5f)->show();
        }
    }

    void onSaveMacro(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;

        auto path = g_bot.getLevelMacroPath(pl->m_level);
        if (g_bot.saveToFile(path)) {
            Notification::create(fmt::format("Saved: {}", path.filename().string()), NotificationIcon::Success, 1.8f)->show();
        } else {
            Notification::create("Failed to save .gdr2", NotificationIcon::Error, 1.5f)->show();
        }
    }

    void onLoadMacro(CCObject*) {
        auto pl = PlayLayer::get();
        if (!pl) return;

        auto path = g_bot.getLevelMacroPath(pl->m_level);
        if (g_bot.loadFromFile(path)) {
            Notification::create(
                fmt::format("Loaded {} inputs", g_bot.replay.inputs.size()),
                NotificationIcon::Success,
                1.8f
            )->show();
        } else {
            Notification::create("No .gdr2 file found for this level", NotificationIcon::Error, 1.5f)->show();
        }
    }
};