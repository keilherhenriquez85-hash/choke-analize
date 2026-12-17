#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {

enum class ThemeStyle {
    DarkRed = 0,
    ClassicGD = 1,
    Geode = 2,
    Rainbow = 3
};

enum class HudCorner {
    TopRight = 0,
    TopLeft = 1,
    BottomRight = 2,
    BottomLeft = 3
};

struct ThemePalette {
    ccColor3B panelBg;
    ccColor3B cardBg;
    ccColor3B rowEven;
    ccColor3B rowOdd;
    ccColor3B accent;
    ccColor3B accentDark;
    ccColor3B borderWhite;
    ccColor3B borderBlack;
    ccColor3B textMain;
    ccColor3B textMuted;
};

struct LevelChokeData {
    std::unordered_map<int, int> deathsByPct;
    int currentStreak = 0;
    int bestStreak = 0;
};

std::string g_activeLevelKey;
std::string g_activeLevelName = "NIVEL";
bool g_highlightTopOne = true;
bool g_showLiveHud = true;
bool g_ignoreEarlyDeaths = false;
bool g_showSharePct = true;
bool g_hudShowTop3 = false;
bool g_hudShowAvg = true;
bool g_hudShowStreak = true;
bool g_hudShowBg = true;
HudCorner g_hudCorner = HudCorner::TopRight;
float g_hudScale = 1.0f;

ThemeStyle g_themeStyle = ThemeStyle::DarkRed;
float g_rainbowPhase = 0.f;

// Inset optimizado para bordes redondeados reales en square02b_001.png
constexpr CCRect kRoundInset = { 22.f, 22.f, 36.f, 36.f };

const char* getThemeName(ThemeStyle style) {
    switch (style) {
        case ThemeStyle::DarkRed: return "ROJO OSCURO";
        case ThemeStyle::ClassicGD: return "GD CLASICO";
        case ThemeStyle::Geode: return "GEODE";
        case ThemeStyle::Rainbow: return "ARCOIRIS";
    }
    return "ROJO OSCURO";
}

const char* getCornerName(HudCorner corner) {
    switch (corner) {
        case HudCorner::TopRight: return "TOP RIGHT";
        case HudCorner::TopLeft: return "TOP LEFT";
        case HudCorner::BottomRight: return "BOT RIGHT";
        case HudCorner::BottomLeft: return "BOT LEFT";
    }
    return "TOP RIGHT";
}

ccColor3B hsvToRgb(float h, float s, float v) {
    h = std::fmod(h, 360.f);
    if (h < 0.f) h += 360.f;
    float c = v * s;
    float x = c * (1.f - std::fabs(std::fmod(h / 60.f, 2.f) - 1.f));
    float m = v - c;
    float r1 = 0.f, g1 = 0.f, b1 = 0.f;

    if (h < 60.f) { r1 = c; g1 = x; }
    else if (h < 120.f) { r1 = x; g1 = c; }
    else if (h < 180.f) { g1 = c; b1 = x; }
    else if (h < 240.f) { g1 = x; b1 = c; }
    else if (h < 300.f) { r1 = x; b1 = c; }
    else { r1 = c; b1 = x; }

    return {
        static_cast<GLubyte>(std::clamp((r1 + m) * 255.f, 0.f, 255.f)),
        static_cast<GLubyte>(std::clamp((g1 + m) * 255.f, 0.f, 255.f)),
        static_cast<GLubyte>(std::clamp((b1 + m) * 255.f, 0.f, 255.f))
    };
}

ThemePalette getCurrentPalette() {
    ThemePalette p;
    p.panelBg = { 82, 84, 88 };
    p.cardBg = { 58, 60, 64 };
    p.rowEven = { 48, 50, 54 };
    p.rowOdd = { 56, 58, 62 };
    p.borderWhite = { 255, 255, 255 };
    p.borderBlack = { 16, 16, 18 };
    p.textMain = { 245, 247, 250 };
    p.textMuted = { 188, 192, 200 };

    switch (g_themeStyle) {
        case ThemeStyle::DarkRed:
            p.accent = { 168, 26, 32 };
            p.accentDark = { 92, 12, 16 };
            break;
        case ThemeStyle::ClassicGD:
            p.accent = { 68, 168, 72 };
            p.accentDark = { 34, 96, 38 };
            break;
        case ThemeStyle::Geode:
            p.accent = { 132, 66, 208 };
            p.accentDark = { 68, 30, 118 };
            break;
        case ThemeStyle::Rainbow:
            p.accent = hsvToRgb(g_rainbowPhase, 0.80f, 0.90f);
            p.accentDark = hsvToRgb(g_rainbowPhase + 15.f, 0.88f, 0.48f);
            break;
    }
    return p;
}

class ChokeStatsManager {
public:
    static ChokeStatsManager& get() {
        static ChokeStatsManager instance;
        return instance;
    }

    static std::string makeLevelKey(GJGameLevel* level) {
        if (!level) return "unknown";
        int id = level->m_levelID.value();
        if (id != 0) {
            return "id_" + std::to_string(id);
        }
        std::string name = level->m_levelName;
        if (name.empty()) name = "unnamed";
        return "local_" + name + "_v" + std::to_string(level->m_levelVersion);
    }

    void resetLevelSession(const std::string& levelKey) {
        if (levelKey.empty()) return;
        m_stats.erase(levelKey);
        Mod::get()->setSavedValue("death-stats-v2", matjson::Value::object());
    }

    void clearAllStats() {
        m_stats.clear();
        Mod::get()->setSavedValue("death-stats-v2", matjson::Value::object());
    }

    void recordDeathOnly(const std::string& levelKey, int percent) {
        if (levelKey.empty() || percent <= 0 || percent > 100) return;
        auto& data = m_stats[levelKey];
        data.deathsByPct[percent]++;
        data.currentStreak = 0;
    }

    void recordNewBestMilestone(const std::string& levelKey, int percent) {
        if (levelKey.empty() || percent <= 0 || percent > 100) return;
        auto& data = m_stats[levelKey];
        data.currentStreak++;
        if (data.currentStreak > data.bestStreak) {
            data.bestStreak = data.currentStreak;
        }
    }

    int getTotalDeaths(const std::string& levelKey) const {
        auto it = m_stats.find(levelKey);
        if (it == m_stats.end()) return 0;
        int total = 0;
        for (const auto& [_, count] : it->second.deathsByPct) {
            total += count;
        }
        return total;
    }

    int getCurrentStreak(const std::string& levelKey) const {
        auto it = m_stats.find(levelKey);
        if (it == m_stats.end()) return 0;
        return it->second.currentStreak;
    }

    int getBestStreak(const std::string& levelKey) const {
        auto it = m_stats.find(levelKey);
        if (it == m_stats.end()) return 0;
        return it->second.bestStreak;
    }

    float getAveragePercent(const std::string& levelKey) const {
        auto it = m_stats.find(levelKey);
        if (it == m_stats.end() || it->second.deathsByPct.empty()) return 0.f;

        long long weightedSum = 0;
        int total = 0;
        for (const auto& [pct, count] : it->second.deathsByPct) {
            weightedSum += static_cast<long long>(pct) * count;
            total += count;
        }
        if (total <= 0) return 0.f;
        return static_cast<float>(weightedSum) / static_cast<float>(total);
    }

    std::vector<std::pair<int, int>> getTopChokes(const std::string& levelKey, size_t limit = 6) const {
        auto it = m_stats.find(levelKey);
        if (it == m_stats.end() || it->second.deathsByPct.empty()) {
            return {};
        }

        std::vector<std::pair<int, int>> list(it->second.deathsByPct.begin(), it->second.deathsByPct.end());
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });

        if (list.size() > limit) {
            list.resize(limit);
        }
        return list;
    }

private:
    std::unordered_map<std::string, LevelChokeData> m_stats;
};

class LiveChokeHud : public CCNode {
public:
    static LiveChokeHud* create() {
        auto ret = new LiveChokeHud();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;

        m_border = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        m_border->setOpacity(170);
        this->addChild(m_border, 0);

        m_bg = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        m_bg->setColor({ 26, 28, 32 });
        m_bg->setOpacity(205);
        this->addChild(m_bg, 1);

        m_headerLbl = CCLabelBMFont::create("CHOKE HUD", "bigFont.fnt");
        m_headerLbl->setScale(0.24f);
        this->addChild(m_headerLbl, 2);

        m_bodyLbl = CCLabelBMFont::create("SIN DATOS", "chatFont.fnt");
        m_bodyLbl->setScale(0.45f);
        this->addChild(m_bodyLbl, 2);

        refresh();
        return true;
    }

    void updateColorsOnly() {
        auto pal = getCurrentPalette();
        m_border->setColor(pal.accent);
        m_headerLbl->setColor(pal.accent);
    }

    void refresh() {
        this->setVisible(g_showLiveHud);
        if (!g_showLiveHud) return;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto pal = getCurrentPalette();

        int totalDeaths = ChokeStatsManager::get().getTotalDeaths(g_activeLevelKey);
        int streak = ChokeStatsManager::get().getCurrentStreak(g_activeLevelKey);
        int bestStreak = ChokeStatsManager::get().getBestStreak(g_activeLevelKey);
        float avgPct = ChokeStatsManager::get().getAveragePercent(g_activeLevelKey);
        size_t maxRows = g_hudShowTop3 ? 3 : 1;
        auto topList = ChokeStatsManager::get().getTopChokes(g_activeLevelKey, maxRows);

        std::string text;
        if (topList.empty() || totalDeaths <= 0) {
            text = "TOP: SIN DATOS\n";
        } else {
            for (size_t i = 0; i < topList.size(); i++) {
                int pct = topList[i].first;
                int cnt = topList[i].second;
                if (g_showSharePct) {
                    int share = (cnt * 100) / totalDeaths;
                    text += fmt::format("#{} {}% ({}) {}%\n", i + 1, pct, cnt, share);
                } else {
                    text += fmt::format("#{} {}% ({})\n", i + 1, pct, cnt);
                }
            }
        }

        text += fmt::format("MUERTES: {}", totalDeaths);
        if (g_hudShowAvg) {
            text += fmt::format(" | PROM: {:.1f}%", avgPct);
        }
        if (g_hudShowStreak) {
            text += fmt::format("\nRACHA: {} | MEJOR: {}", streak, bestStreak);
        }

        m_bodyLbl->setString(text.c_str());
        m_bodyLbl->setColor(pal.textMain);
        m_headerLbl->setColor(pal.accent);
        m_border->setColor(pal.accent);

        float textW = m_bodyLbl->getContentSize().width * 0.45f;
        float textH = m_bodyLbl->getContentSize().height * 0.45f;
        float boxW = std::max(138.f, textW + 18.f);
        float boxH = std::max(38.f, textH + 22.f);

        m_bg->setVisible(g_hudShowBg);
        m_border->setVisible(g_hudShowBg);
        m_bg->setContentSize({ boxW, boxH });
        m_border->setContentSize({ boxW + 3.f, boxH + 3.f });

        this->setContentSize({ boxW, boxH });
        this->setScale(g_hudScale);

        m_bg->setPosition({ boxW * 0.5f, boxH * 0.5f });
        m_border->setPosition({ boxW * 0.5f, boxH * 0.5f });

        bool isRight = (g_hudCorner == HudCorner::TopRight || g_hudCorner == HudCorner::BottomRight);
        bool isTop = (g_hudCorner == HudCorner::TopRight || g_hudCorner == HudCorner::TopLeft);

        m_headerLbl->setAnchorPoint({ isRight ? 1.f : 0.f, 1.f });
        m_headerLbl->setPosition({ isRight ? boxW - 8.f : 8.f, boxH - 5.f });

        m_bodyLbl->setAnchorPoint({ isRight ? 1.f : 0.f, 1.f });
        m_bodyLbl->setAlignment(isRight ? kCCTextAlignmentRight : kCCTextAlignmentLeft);
        m_bodyLbl->setPosition({ isRight ? boxW - 8.f : 8.f, boxH - 17.f });

        this->setAnchorPoint({ isRight ? 1.f : 0.f, isTop ? 1.f : 0.f });
        float padX = 10.f;
        float padTop = 28.f;
        float padBottom = 14.f;
        this->setPosition({
            isRight ? winSize.width - padX : padX,
            isTop ? winSize.height - padTop : padBottom
        });
    }

private:
    CCScale9Sprite* m_border = nullptr;
    CCScale9Sprite* m_bg = nullptr;
    CCLabelBMFont* m_headerLbl = nullptr;
    CCLabelBMFont* m_bodyLbl = nullptr;
};

LiveChokeHud* g_liveHud = nullptr;

void refreshActiveLiveHud() {
    if (g_liveHud && g_liveHud->getParent()) {
        g_liveHud->refresh();
    }
}

class ChokeAnalyzerModal : public CCLayerColor {
public:
    enum class Tab {
        Stats,
        Hud,
        Look,
        Info
    };

    static ChokeAnalyzerModal* create() {
        auto ret = new ChokeAnalyzerModal();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init() override {
        if (!CCLayerColor::initWithColor({ 0, 0, 0, 175 })) {
            return false;
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float panelW = std::min(486.f, winSize.width - 24.f);
        float panelH = std::min(278.f, winSize.height - 24.f);
        float cx = winSize.width * 0.5f;
        float cy = winSize.height * 0.5f;

        auto pal = getCurrentPalette();

        auto whiteOuter = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        whiteOuter->setContentSize({ panelW + 4.f, panelH + 4.f });
        whiteOuter->setColor(pal.borderWhite);
        whiteOuter->setOpacity(240);
        whiteOuter->setPosition({ cx, cy });
        this->addChild(whiteOuter, 1);

        auto darkRing = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        darkRing->setContentSize({ panelW, panelH });
        darkRing->setColor(pal.borderBlack);
        darkRing->setOpacity(255);
        darkRing->setPosition({ cx, cy });
        this->addChild(darkRing, 2);

        m_window = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        m_window->setContentSize({ panelW - 3.f, panelH - 3.f });
        m_window->setColor(pal.panelBg);
        m_window->setOpacity(255);
        m_window->setPosition({ cx, cy });
        this->addChild(m_window, 3);

        auto titleLbl = CCLabelBMFont::create("CHOKE ANALYZER", "bigFont.fnt");
        titleLbl->setScale(0.54f);
        titleLbl->setColor(pal.textMain);
        titleLbl->setPosition({ cx, cy + panelH * 0.5f - 17.f });
        this->addChild(titleLbl, 4);

        m_menu = CCMenu::create();
        m_menu->setPosition({ 0.f, 0.f });
        this->addChild(m_menu, 5);

        auto closeSpr = CCSprite::createWithSpriteFrameName("GJ_closeBtn_001.png");
        if (closeSpr) {
            closeSpr->setScale(0.74f);
            auto closeBtn = CCMenuItemSpriteExtra::create(
                closeSpr,
                this,
                menu_selector(ChokeAnalyzerModal::onClose)
            );
            closeBtn->setPosition({ cx - panelW * 0.5f + 10.f, cy + panelH * 0.5f - 10.f });
            m_menu->addChild(closeBtn);
        }

        auto infoBtn = makeRobTopButton("INFO", 54.f, 20.f, { 118, 121, 127 }, { 74, 76, 80 }, menu_selector(ChokeAnalyzerModal::onTabInfo), false);
        infoBtn->setPosition({ cx + panelW * 0.5f - 38.f, cy + panelH * 0.5f - 17.f });
        m_menu->addChild(infoBtn);

        buildHeaderTabs(cx, cy, panelW, panelH);

        m_contentNode = CCNode::create();
        this->addChild(m_contentNode, 4);

        m_contentMenu = CCMenu::create();
        m_contentMenu->setPosition({ 0.f, 0.f });
        this->addChild(m_contentMenu, 6);

        refreshView(cx, cy, panelW, panelH);
        this->scheduleUpdate();
        return true;
    }

    // Actualiza solo colores en modo arcoíris SIN destruir botones (evita que se bloqueen)
    void update(float dt) override {
        if (g_themeStyle != ThemeStyle::Rainbow) return;
        g_rainbowPhase = std::fmod(g_rainbowPhase + dt * 65.f, 360.f);
        auto pal = getCurrentPalette();

        for (auto* lbl : m_accentLabels) {
            if (lbl) lbl->setColor(pal.accent);
        }
        for (auto* spr : m_accentSprites) {
            if (spr) spr->setColor(pal.accent);
        }
        for (auto* spr : m_accentDarkSprites) {
            if (spr) spr->setColor(pal.accentDark);
        }
        for (auto* line : m_accentLines) {
            if (line) line->setColor(pal.accent);
        }
        if (g_liveHud && g_liveHud->getParent()) {
            g_liveHud->updateColorsOnly();
        }
    }

    void onEnter() override {
        CCLayerColor::onEnter();
        if (!m_touchRegistered) {
            CCTouchDispatcher::get()->addTargetedDelegate(this, -500, true);
            m_touchRegistered = true;
        }
    }

    void onExit() override {
        if (m_touchRegistered) {
            CCTouchDispatcher::get()->removeDelegate(this);
            m_touchRegistered = false;
        }
        CCLayerColor::onExit();
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        return true;
    }

private:
    CCScale9Sprite* m_window = nullptr;
    CCMenu* m_menu = nullptr;
    CCMenu* m_contentMenu = nullptr;
    CCNode* m_contentNode = nullptr;
    Tab m_currentTab = Tab::Stats;
    bool m_touchRegistered = false;

    CCLabelBMFont* m_tabLblStats = nullptr;
    CCLabelBMFont* m_tabLblHud = nullptr;
    CCLabelBMFont* m_tabLblLook = nullptr;
    CCLabelBMFont* m_tabLblInfo = nullptr;
    CCLayerColor* m_tabLineStats = nullptr;
    CCLayerColor* m_tabLineHud = nullptr;
    CCLayerColor* m_tabLineLook = nullptr;
    CCLayerColor* m_tabLineInfo = nullptr;

    std::vector<CCLabelBMFont*> m_accentLabels;
    std::vector<CCScale9Sprite*> m_accentSprites;
    std::vector<CCScale9Sprite*> m_accentDarkSprites;
    std::vector<CCLayerColor*> m_accentLines;

    CCMenuItemSpriteExtra* makeRobTopButton(
        const char* text,
        float w,
        float h,
        ccColor3B fillColor,
        ccColor3B bevelColor,
        SEL_MenuHandler selector,
        bool trackTheme = true
    ) {
        auto pal = getCurrentPalette();
        float safeW = std::max(24.f, w);
        float safeH = std::max(16.f, h);

        auto glowWhite = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        glowWhite->setContentSize({ safeW + 4.f, safeH + 4.f });
        glowWhite->setColor(pal.borderWhite);
        glowWhite->setOpacity(235);

        float cx = (safeW + 4.f) * 0.5f;
        float cy = (safeH + 4.f) * 0.5f;

        auto blackOutline = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        blackOutline->setContentSize({ safeW, safeH });
        blackOutline->setColor(pal.borderBlack);
        blackOutline->setOpacity(255);
        blackOutline->setPosition({ cx, cy });
        glowWhite->addChild(blackOutline, 1);

        auto bevel = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        bevel->setContentSize({ std::max(10.f, safeW - 3.f), std::max(10.f, safeH - 3.f) });
        bevel->setColor(bevelColor);
        bevel->setOpacity(255);
        bevel->setPosition({ cx, cy - 0.8f });
        glowWhite->addChild(bevel, 2);

        auto body = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        body->setContentSize({ std::max(10.f, safeW - 3.f), std::max(9.f, safeH - 5.5f) });
        body->setColor(fillColor);
        body->setOpacity(255);
        body->setPosition({ cx, cy + 1.0f });
        glowWhite->addChild(body, 3);

        if (trackTheme) {
            m_accentSprites.push_back(body);
            m_accentDarkSprites.push_back(bevel);
        }

        auto lbl = CCLabelBMFont::create(text, "bigFont.fnt");
        float scale = std::min(0.40f, (safeW - 18.f) / std::max(1.f, lbl->getContentSize().width));
        lbl->setScale(scale);
        lbl->setColor(pal.textMain);
        lbl->setPosition({ cx, cy + 1.f });
        glowWhite->addChild(lbl, 4);

        return CCMenuItemSpriteExtra::create(glowWhite, this, selector);
    }

    CCMenuItemSpriteExtra* makeTextTab(
        const char* title,
        float x,
        float y,
        float w,
        SEL_MenuHandler selector,
        CCLabelBMFont*& outLbl,
        CCLayerColor*& outLine
    ) {
        auto pal = getCurrentPalette();
        auto container = CCNode::create();
        container->setContentSize({ w, 22.f });

        outLbl = CCLabelBMFont::create(title, "bigFont.fnt");
        outLbl->setScale(0.35f);
        outLbl->setPosition({ w * 0.5f, 12.f });
        container->addChild(outLbl, 1);

        float lineW = std::min(w - 6.f, outLbl->getContentSize().width * 0.35f + 8.f);
        outLine = CCLayerColor::create({ pal.accent.r, pal.accent.g, pal.accent.b, 255 }, lineW, 2.f);
        outLine->setPosition({ (w - lineW) * 0.5f, 2.f });
        container->addChild(outLine, 2);
        m_accentLines.push_back(outLine);

        auto btn = CCMenuItemSpriteExtra::create(container, this, selector);
        btn->setPosition({ x + w * 0.5f, y });
        return btn;
    }

    void buildHeaderTabs(float cx, float cy, float panelW, float panelH) {
        float tabY = cy + panelH * 0.5f - 44.f;
        float startX = cx - panelW * 0.5f + 22.f;
        float tabW = 74.f;

        m_menu->addChild(makeTextTab("STATS", startX, tabY, tabW, menu_selector(ChokeAnalyzerModal::onTabStats), m_tabLblStats, m_tabLineStats));
        m_menu->addChild(makeTextTab("HUD", startX + tabW + 6.f, tabY, tabW, menu_selector(ChokeAnalyzerModal::onTabHud), m_tabLblHud, m_tabLineHud));
        m_menu->addChild(makeTextTab("LOOK", startX + (tabW + 6.f) * 2.f, tabY, tabW, menu_selector(ChokeAnalyzerModal::onTabLook), m_tabLblLook, m_tabLineLook));
        m_menu->addChild(makeTextTab("INFO", startX + (tabW + 6.f) * 3.f, tabY, tabW, menu_selector(ChokeAnalyzerModal::onTabInfo), m_tabLblInfo, m_tabLineInfo));
    }

    void updateTabsVisual() {
        auto pal = getCurrentPalette();
        auto apply = [&](CCLabelBMFont* lbl, CCLayerColor* line, bool active) {
            if (lbl) lbl->setColor(active ? pal.textMain : pal.textMuted);
            if (line) {
                line->setColor(pal.accent);
                line->setVisible(active);
            }
        };
        apply(m_tabLblStats, m_tabLineStats, m_currentTab == Tab::Stats);
        apply(m_tabLblHud, m_tabLineHud, m_currentTab == Tab::Hud);
        apply(m_tabLblLook, m_tabLineLook, m_currentTab == Tab::Look);
        apply(m_tabLblInfo, m_tabLineInfo, m_currentTab == Tab::Info);
    }

    CCMenuItemSpriteExtra* makeCircleActionButton(
        const char* labelText,
        const char* symbolText,
        float cx,
        float cy,
        SEL_MenuHandler selector
    ) {
        auto pal = getCurrentPalette();
        auto node = CCNode::create();
        node->setContentSize({ 56.f, 46.f });

        float centerX = 28.f;
        float centerY = 29.f;
        float r = 11.f;

        auto circle = CCDrawNode::create();
        circle->drawCircle({ centerX, centerY }, r + 2.4f, { 1.f, 1.f, 1.f, 0.90f }, 0.f, { 0.f, 0.f, 0.f, 0.f }, 36);
        circle->drawCircle({ centerX, centerY }, r + 0.8f, { pal.borderBlack.r / 255.f, pal.borderBlack.g / 255.f, pal.borderBlack.b / 255.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f }, 36);
        circle->drawCircle({ centerX, centerY }, r - 0.8f, { pal.accent.r / 255.f, pal.accent.g / 255.f, pal.accent.b / 255.f, 1.f }, 1.2f, { pal.accentDark.r / 255.f, pal.accentDark.g / 255.f, pal.accentDark.b / 255.f, 1.f }, 36);
        node->addChild(circle, 1);

        auto sym = CCLabelBMFont::create(symbolText, "bigFont.fnt");
        sym->setScale(0.26f);
        sym->setColor(pal.textMain);
        sym->setPosition({ centerX, centerY + 0.5f });
        node->addChild(sym, 2);

        auto sub = CCLabelBMFont::create(labelText, "bigFont.fnt");
        sub->setScale(0.21f);
        sub->setColor(pal.textMain);
        sub->setPosition({ centerX, 7.5f });
        node->addChild(sub, 2);

        auto btn = CCMenuItemSpriteExtra::create(node, this, selector);
        btn->setPosition({ cx, cy });
        return btn;
    }

    void addSettingRow(
        const char* settingName,
        const char* valueText,
        float rowX,
        float rowY,
        float rowW,
        bool isAccentVal,
        SEL_MenuHandler onPrev,
        SEL_MenuHandler onNext
    ) {
        auto pal = getCurrentPalette();

        auto bg = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        bg->setContentSize({ rowW, 23.f });
        bg->setColor({ 56, 58, 63 });
        bg->setOpacity(245);
        bg->setAnchorPoint({ 0.f, 0.5f });
        bg->setPosition({ rowX, rowY });
        m_contentNode->addChild(bg, 1);

        auto nameLbl = CCLabelBMFont::create(settingName, "bigFont.fnt");
        nameLbl->setScale(0.26f);
        nameLbl->setColor(pal.textMain);
        nameLbl->setAnchorPoint({ 0.f, 0.5f });
        nameLbl->setPosition({ rowX + 10.f, rowY + 0.5f });
        m_contentNode->addChild(nameLbl, 2);

        float rightEdge = rowX + rowW - 10.f;

        auto nextLbl = CCLabelBMFont::create(">", "bigFont.fnt");
        nextLbl->setScale(0.32f);
        nextLbl->setColor(pal.accent);
        m_accentLabels.push_back(nextLbl);
        auto nextBtn = CCMenuItemSpriteExtra::create(nextLbl, this, onNext);
        nextBtn->setPosition({ rightEdge - 6.f, rowY + 0.5f });
        m_contentMenu->addChild(nextBtn);

        auto valBox = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        valBox->setContentSize({ 74.f, 16.f });
        valBox->setColor({ 34, 36, 40 });
        valBox->setOpacity(255);
        valBox->setPosition({ rightEdge - 52.f, rowY });
        m_contentNode->addChild(valBox, 2);

        auto valLbl = CCLabelBMFont::create(valueText, "bigFont.fnt");
        valLbl->setScale(std::min(0.23f, 66.f / std::max(1.f, valLbl->getContentSize().width)));
        valLbl->setColor(isAccentVal ? pal.accent : pal.textMuted);
        if (isAccentVal) m_accentLabels.push_back(valLbl);
        valLbl->setPosition({ rightEdge - 52.f, rowY + 0.5f });
        m_contentNode->addChild(valLbl, 3);

        auto prevLbl = CCLabelBMFont::create("<", "bigFont.fnt");
        prevLbl->setScale(0.32f);
        prevLbl->setColor(pal.accent);
        m_accentLabels.push_back(prevLbl);
        auto prevBtn = CCMenuItemSpriteExtra::create(prevLbl, this, onPrev);
        prevBtn->setPosition({ rightEdge - 98.f, rowY + 0.5f });
        m_contentMenu->addChild(prevBtn);
    }

    void refreshView(float cx, float cy, float panelW, float panelH) {
        updateTabsVisual();
        m_contentNode->removeAllChildren();
        m_contentMenu->removeAllChildren();
        m_accentLabels.clear();
        m_accentSprites.clear();
        m_accentDarkSprites.clear();

        auto pal = getCurrentPalette();

        float leftMargin = cx - panelW * 0.5f + 16.f;
        float rightEdge = cx + panelW * 0.5f - 16.f;
        float contentW = rightEdge - leftMargin;

        float barY = cy + panelH * 0.5f - 69.f;
        auto barBg = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        barBg->setContentSize({ contentW, 22.f });
        barBg->setColor(pal.cardBg);
        barBg->setOpacity(250);
        barBg->setAnchorPoint({ 0.f, 0.5f });
        barBg->setPosition({ leftMargin, barY });
        m_contentNode->addChild(barBg, 1);

        int totalDeaths = ChokeStatsManager::get().getTotalDeaths(g_activeLevelKey);
        int streak = ChokeStatsManager::get().getCurrentStreak(g_activeLevelKey);
        int bestStreak = ChokeStatsManager::get().getBestStreak(g_activeLevelKey);
        float avgPct = ChokeStatsManager::get().getAveragePercent(g_activeLevelKey);

        auto lvlLbl = CCLabelBMFont::create(g_activeLevelName.c_str(), "bigFont.fnt");
        lvlLbl->setScale(std::min(0.32f, 125.f / std::max(1.f, lvlLbl->getContentSize().width)));
        lvlLbl->setColor(pal.textMain);
        lvlLbl->setAnchorPoint({ 0.f, 0.5f });
        lvlLbl->setPosition({ leftMargin + 10.f, barY + 0.5f });
        m_contentNode->addChild(lvlLbl, 2);

        auto statusHint = CCLabelBMFont::create(
            fmt::format("Muertes: {}  •  Prom: {:.1f}%  •  Racha: {} (Mejor {})", totalDeaths, avgPct, streak, bestStreak).c_str(),
            "chatFont.fnt"
        );
        statusHint->setScale(0.43f);
        statusHint->setColor(pal.textMuted);
        statusHint->setAnchorPoint({ 0.f, 0.5f });
        statusHint->setPosition({ leftMargin + 135.f, barY });
        m_contentNode->addChild(statusHint, 2);

        auto pillBg = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        pillBg->setContentSize({ 64.f, 15.f });
        pillBg->setColor({ 34, 36, 40 });
        pillBg->setOpacity(255);
        pillBg->setAnchorPoint({ 1.f, 0.5f });
        pillBg->setPosition({ rightEdge - 6.f, barY });
        m_contentNode->addChild(pillBg, 2);

        auto pillLbl = CCLabelBMFont::create(totalDeaths > 0 ? "ACTIVO" : "CERO", "bigFont.fnt");
        pillLbl->setScale(0.22f);
        pillLbl->setColor(totalDeaths > 0 ? pal.accent : pal.textMuted);
        if (totalDeaths > 0) m_accentLabels.push_back(pillLbl);
        pillLbl->setPosition({ rightEdge - 38.f, barY + 0.5f });
        m_contentNode->addChild(pillLbl, 3);

        float bodyTop = barY - 16.f;
        float bodyBottom = cy - panelH * 0.5f + 14.f;
        float bodyH = bodyTop - bodyBottom;
        float leftW = contentW * 0.36f;

        auto leftPanel = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        leftPanel->setContentSize({ leftW, bodyH });
        leftPanel->setColor(pal.cardBg);
        leftPanel->setOpacity(245);
        leftPanel->setAnchorPoint({ 0.f, 1.f });
        leftPanel->setPosition({ leftMargin, bodyTop });
        m_contentNode->addChild(leftPanel, 1);

        float rightX = leftMargin + leftW + 10.f;
        float rightW = contentW - leftW - 10.f;

        auto rightPanel = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        rightPanel->setContentSize({ rightW, bodyH });
        rightPanel->setColor({ 64, 66, 70 });
        rightPanel->setOpacity(245);
        rightPanel->setAnchorPoint({ 0.f, 1.f });
        rightPanel->setPosition({ rightX, bodyTop });
        m_contentNode->addChild(rightPanel, 1);

        if (m_currentTab == Tab::Stats) {
            auto topList = ChokeStatsManager::get().getTopChokes(g_activeLevelKey, 6);
            float rowH = (bodyH - 12.f) / 6.f;

            for (int i = 0; i < 6; i++) {
                float ry = bodyTop - 6.f - rowH * (i + 0.5f);
                auto stripe = CCLayerColor::create(
                    (i % 2 == 0)
                        ? ccColor4B{ pal.rowEven.r, pal.rowEven.g, pal.rowEven.b, 220 }
                        : ccColor4B{ pal.rowOdd.r, pal.rowOdd.g, pal.rowOdd.b, 220 },
                    leftW - 8.f,
                    rowH - 2.f
                );
                stripe->setPosition({ leftMargin + 4.f, ry - (rowH - 2.f) * 0.5f });
                m_contentNode->addChild(stripe, 2);

                auto idxLbl = CCLabelBMFont::create(fmt::format("#{}", i + 1).c_str(), "bigFont.fnt");
                idxLbl->setScale(0.25f);
                bool hi = (i == 0 && g_highlightTopOne && !topList.empty());
                idxLbl->setColor(hi ? pal.accent : pal.textMain);
                if (hi) m_accentLabels.push_back(idxLbl);
                idxLbl->setAnchorPoint({ 0.f, 0.5f });
                idxLbl->setPosition({ leftMargin + 10.f, ry });
                m_contentNode->addChild(idxLbl, 3);

                std::string valStr = "-";
                if (static_cast<size_t>(i) < topList.size() && totalDeaths > 0) {
                    int pct = topList[i].first;
                    int cnt = topList[i].second;
                    valStr = g_showSharePct
                        ? fmt::format("{}% ({}) {}%", pct, cnt, (cnt * 100) / totalDeaths)
                        : fmt::format("{}% ({})", pct, cnt);
                }
                auto valLbl = CCLabelBMFont::create(valStr.c_str(), "bigFont.fnt");
                valLbl->setScale(std::min(0.24f, (leftW - 44.f) / std::max(1.f, valLbl->getContentSize().width)));
                valLbl->setColor(hi ? pal.accent : pal.textMuted);
                if (hi) m_accentLabels.push_back(valLbl);
                valLbl->setAnchorPoint({ 1.f, 0.5f });
                valLbl->setPosition({ leftMargin + leftW - 10.f, ry });
                m_contentNode->addChild(valLbl, 3);
            }

            float mainBtnW = rightW - 24.f;
            float mainBtnH = 28.f;
            float mainBtnY = bodyTop - 22.f;
            auto mainBtn = makeRobTopButton("REINICIAR NIVEL", mainBtnW, mainBtnH, pal.accent, pal.accentDark, menu_selector(ChokeAnalyzerModal::onClearLevel));
            mainBtn->setPosition({ rightX + rightW * 0.5f, mainBtnY });
            m_contentMenu->addChild(mainBtn);

            float circY = mainBtnY - 40.f;
            float spanW = rightW - 24.f;
            float stepX = spanW / 4.f;
            float cStart = rightX + 12.f + stepX * 0.5f;

            m_contentMenu->addChild(makeCircleActionButton("HUD", g_showLiveHud ? "ON" : "OFF", cStart, circY, menu_selector(ChokeAnalyzerModal::onToggleLiveHud)));
            m_contentMenu->addChild(makeCircleActionButton("LIMPIAR", "X", cStart + stepX, circY, menu_selector(ChokeAnalyzerModal::onClearAllAsk)));
            m_contentMenu->addChild(makeCircleActionButton("MODO", "1X", cStart + stepX * 2.f, circY, menu_selector(ChokeAnalyzerModal::onModeInfo)));
            m_contentMenu->addChild(makeCircleActionButton("YT", "YT", cStart + stepX * 3.f, circY, menu_selector(ChokeAnalyzerModal::onOpenYouTube)));

            float rW = rightW - 16.f;
            float rX = rightX + 8.f;
            float s1Y = circY - 35.f;
            float s2Y = s1Y - 27.f;

            addSettingRow("STATS EN JUEGO", g_showLiveHud ? "ON" : "OFF", rX, s1Y, rW, g_showLiveHud, menu_selector(ChokeAnalyzerModal::onToggleLiveHud), menu_selector(ChokeAnalyzerModal::onToggleLiveHud));
            addSettingRow("RESALTAR TOP #1", g_highlightTopOne ? "ON" : "OFF", rX, s2Y, rW, g_highlightTopOne, menu_selector(ChokeAnalyzerModal::onToggleHighlight), menu_selector(ChokeAnalyzerModal::onToggleHighlight));

        } else if (m_currentTab == Tab::Hud) {
            // Vista previa en vivo del HUD en la columna izquierda
            auto prevTitle = CCLabelBMFont::create("VISTA PREVIA HUD", "bigFont.fnt");
            prevTitle->setScale(0.24f);
            prevTitle->setColor(pal.accent);
            m_accentLabels.push_back(prevTitle);
            prevTitle->setPosition({ leftMargin + leftW * 0.5f, bodyTop - 16.f });
            m_contentNode->addChild(prevTitle, 2);

            auto prevScreen = CCScale9Sprite::create("square02b_001.png", kRoundInset);
            prevScreen->setContentSize({ leftW - 16.f, bodyH - 42.f });
            prevScreen->setColor({ 18, 20, 24 });
            prevScreen->setOpacity(255);
            prevScreen->setPosition({ leftMargin + leftW * 0.5f, bodyTop - bodyH * 0.5f - 6.f });
            m_contentNode->addChild(prevScreen, 2);

            std::string pText = g_hudShowTop3
                ? "#1 45% (4) 40%\n#2 18% (3) 30%\n#3 72% (2) 20%\n"
                : "#1 45% (4) 40%\n";
            pText += "MUERTES: 10";
            if (g_hudShowAvg) pText += " | PROM: 38.5%";
            if (g_hudShowStreak) pText += "\nRACHA: 2 | MEJOR: 5";

            auto prevHeader = CCLabelBMFont::create("CHOKE HUD", "bigFont.fnt");
            prevHeader->setScale(0.22f);
            prevHeader->setColor(pal.accent);
            m_accentLabels.push_back(prevHeader);
            prevHeader->setPosition({ leftMargin + leftW * 0.5f, bodyTop - 52.f });
            m_contentNode->addChild(prevHeader, 3);

            auto prevBody = CCLabelBMFont::create(pText.c_str(), "chatFont.fnt");
            prevBody->setScale(0.42f);
            prevBody->setColor(pal.textMain);
            prevBody->setAlignment(kCCTextAlignmentCenter);
            prevBody->setPosition({ leftMargin + leftW * 0.5f, bodyTop - 88.f });
            m_contentNode->addChild(prevBody, 3);

            float rW = rightW - 16.f;
            float rX = rightX + 8.f;
            float y1 = bodyTop - 18.f;
            float y2 = y1 - 26.f;
            float y3 = y2 - 26.f;
            float y4 = y3 - 26.f;
            float y5 = y4 - 26.f;
            float y6 = y5 - 26.f;

            addSettingRow("FILAS EN HUD", g_hudShowTop3 ? "TOP 3" : "TOP 1", rX, y1, rW, true, menu_selector(ChokeAnalyzerModal::onToggleHudTop3), menu_selector(ChokeAnalyzerModal::onToggleHudTop3));
            addSettingRow("MOSTRAR PROMEDIO", g_hudShowAvg ? "ON" : "OFF", rX, y2, rW, g_hudShowAvg, menu_selector(ChokeAnalyzerModal::onToggleHudAvg), menu_selector(ChokeAnalyzerModal::onToggleHudAvg));
            addSettingRow("MOSTRAR RACHAS", g_hudShowStreak ? "ON" : "OFF", rX, y3, rW, g_hudShowStreak, menu_selector(ChokeAnalyzerModal::onToggleHudStreak), menu_selector(ChokeAnalyzerModal::onToggleHudStreak));
            addSettingRow("FONDO / CAJA", g_hudShowBg ? "ON" : "OFF", rX, y4, rW, g_hudShowBg, menu_selector(ChokeAnalyzerModal::onToggleHudBg), menu_selector(ChokeAnalyzerModal::onToggleHudBg));
            addSettingRow("ESQUINA HUD", getCornerName(g_hudCorner), rX, y5, rW, true, menu_selector(ChokeAnalyzerModal::onPrevCorner), menu_selector(ChokeAnalyzerModal::onNextCorner));
            addSettingRow("TAMANO HUD", fmt::format("{}%", static_cast<int>(std::round(g_hudScale * 100.f))).c_str(), rX, y6, rW, true, menu_selector(ChokeAnalyzerModal::onPrevScale), menu_selector(ChokeAnalyzerModal::onNextScale));

        } else if (m_currentTab == Tab::Look) {
            auto sumTitle = CCLabelBMFont::create("ESTILO ACTUAL", "bigFont.fnt");
            sumTitle->setScale(0.28f);
            sumTitle->setColor(pal.accent);
            m_accentLabels.push_back(sumTitle);
            sumTitle->setPosition({ leftMargin + leftW * 0.5f, bodyTop - 22.f });
            m_contentNode->addChild(sumTitle, 2);

            auto sumBody = CCLabelBMFont::create(
                fmt::format("{}\n\nPROMEDIO: {:.1f}%\nMEJOR RACHA: {}\nMUERTES: {}", getThemeName(g_themeStyle), avgPct, bestStreak, totalDeaths).c_str(),
                "bigFont.fnt"
            );
            sumBody->setScale(0.23f);
            sumBody->setColor(pal.textMain);
            sumBody->setAlignment(kCCTextAlignmentCenter);
            sumBody->setPosition({ leftMargin + leftW * 0.5f, bodyTop - bodyH * 0.55f });
            m_contentNode->addChild(sumBody, 2);

            float rW = rightW - 16.f;
            float rX = rightX + 8.f;
            float y1 = bodyTop - 22.f;
            float y2 = y1 - 30.f;
            float y3 = y2 - 30.f;
            float y4 = y3 - 30.f;
            float y5 = y4 - 30.f;

            addSettingRow("ESTILO / TEMA", getThemeName(g_themeStyle), rX, y1, rW, true, menu_selector(ChokeAnalyzerModal::onPrevTheme), menu_selector(ChokeAnalyzerModal::onNextTheme));
            addSettingRow("ESTADISTICAS EN VIVO", g_showLiveHud ? "ON" : "OFF", rX, y2, rW, g_showLiveHud, menu_selector(ChokeAnalyzerModal::onToggleLiveHud), menu_selector(ChokeAnalyzerModal::onToggleLiveHud));
            addSettingRow("RESALTAR TOP #1", g_highlightTopOne ? "ON" : "OFF", rX, y3, rW, g_highlightTopOne, menu_selector(ChokeAnalyzerModal::onToggleHighlight), menu_selector(ChokeAnalyzerModal::onToggleHighlight));
            addSettingRow("IGNORAR <= 2%", g_ignoreEarlyDeaths ? "ON" : "OFF", rX, y4, rW, g_ignoreEarlyDeaths, menu_selector(ChokeAnalyzerModal::onToggleIgnoreEarly), menu_selector(ChokeAnalyzerModal::onToggleIgnoreEarly));
            addSettingRow("MOSTRAR % APORTE", g_showSharePct ? "ON" : "OFF", rX, y5, rW, g_showSharePct, menu_selector(ChokeAnalyzerModal::onToggleSharePct), menu_selector(ChokeAnalyzerModal::onToggleSharePct));

        } else {
            auto brandTitle = CCLabelBMFont::create("CHOKE ANALYZER", "bigFont.fnt");
            brandTitle->setScale(0.28f);
            brandTitle->setColor(pal.accent);
            m_accentLabels.push_back(brandTitle);
            brandTitle->setPosition({ leftMargin + leftW * 0.5f, bodyTop - 22.f });
            m_contentNode->addChild(brandTitle, 2);

            auto brandSub = CCLabelBMFont::create("GEODE v6\nMOD POR KEILHERGD\n\nREINICIO AL SALIR\nDE CADA NIVEL", "bigFont.fnt");
            brandSub->setScale(0.22f);
            brandSub->setColor(pal.textMain);
            brandSub->setAlignment(kCCTextAlignmentCenter);
            brandSub->setPosition({ leftMargin + leftW * 0.5f, bodyTop - bodyH * 0.55f });
            m_contentNode->addChild(brandSub, 2);

            auto infoTitle = CCLabelBMFont::create("INFORMACION DEL SISTEMA", "bigFont.fnt");
            infoTitle->setScale(0.30f);
            infoTitle->setColor(pal.textMain);
            infoTitle->setAnchorPoint({ 0.f, 0.5f });
            infoTitle->setPosition({ rightX + 12.f, bodyTop - 18.f });
            m_contentNode->addChild(infoTitle, 2);

            auto infoDesc = CCLabelBMFont::create(
                "• Registra unicamente cuando mueres en Modo Normal.\n"
                "• Al salir del nivel se reinician las muertes a cero.\n"
                "• Configura esquina, tamano y filas en la pestana HUD.\n"
                "• Cambia entre Rojo Oscuro, GD Clasico, Geode y Arcoiris.",
                "chatFont.fnt"
            );
            infoDesc->setScale(0.46f);
            infoDesc->setColor(pal.textMuted);
            infoDesc->setAnchorPoint({ 0.f, 1.f });
            infoDesc->setPosition({ rightX + 12.f, bodyTop - 34.f });
            m_contentNode->addChild(infoDesc, 2);

            auto ytBtn = makeRobTopButton("YOUTUBE  •  KEILHERGD", rightW - 28.f, 28.f, pal.accent, pal.accentDark, menu_selector(ChokeAnalyzerModal::onOpenYouTube));
            ytBtn->setPosition({ rightX + rightW * 0.5f, bodyBottom + 20.f });
            m_contentMenu->addChild(ytBtn);
        }
    }

    void reloadCurrentView() {
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float panelW = std::min(486.f, winSize.width - 24.f);
        float panelH = std::min(278.f, winSize.height - 24.f);
        refreshView(winSize.width * 0.5f, winSize.height * 0.5f, panelW, panelH);
    }

    void onTabStats(CCObject*) { m_currentTab = Tab::Stats; reloadCurrentView(); }
    void onTabHud(CCObject*) { m_currentTab = Tab::Hud; reloadCurrentView(); }
    void onTabLook(CCObject*) { m_currentTab = Tab::Look; reloadCurrentView(); }
    void onTabInfo(CCObject*) { m_currentTab = Tab::Info; reloadCurrentView(); }

    void onPrevTheme(CCObject*) {
        g_themeStyle = static_cast<ThemeStyle>((static_cast<int>(g_themeStyle) + 3) % 4);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onNextTheme(CCObject*) {
        g_themeStyle = static_cast<ThemeStyle>((static_cast<int>(g_themeStyle) + 1) % 4);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onToggleHudTop3(CCObject*) { g_hudShowTop3 = !g_hudShowTop3; refreshActiveLiveHud(); reloadCurrentView(); }
    void onToggleHudAvg(CCObject*) { g_hudShowAvg = !g_hudShowAvg; refreshActiveLiveHud(); reloadCurrentView(); }
    void onToggleHudStreak(CCObject*) { g_hudShowStreak = !g_hudShowStreak; refreshActiveLiveHud(); reloadCurrentView(); }
    void onToggleHudBg(CCObject*) { g_hudShowBg = !g_hudShowBg; refreshActiveLiveHud(); reloadCurrentView(); }

    void onPrevCorner(CCObject*) {
        g_hudCorner = static_cast<HudCorner>((static_cast<int>(g_hudCorner) + 3) % 4);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onNextCorner(CCObject*) {
        g_hudCorner = static_cast<HudCorner>((static_cast<int>(g_hudCorner) + 1) % 4);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onPrevScale(CCObject*) {
        g_hudScale = std::max(0.70f, g_hudScale - 0.15f);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onNextScale(CCObject*) {
        g_hudScale = std::min(1.30f, g_hudScale + 0.15f);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onToggleLiveHud(CCObject*) { g_showLiveHud = !g_showLiveHud; refreshActiveLiveHud(); reloadCurrentView(); }
    void onToggleHighlight(CCObject*) { g_highlightTopOne = !g_highlightTopOne; refreshActiveLiveHud(); reloadCurrentView(); }
    void onToggleIgnoreEarly(CCObject*) { g_ignoreEarlyDeaths = !g_ignoreEarlyDeaths; reloadCurrentView(); }
    void onToggleSharePct(CCObject*) { g_showSharePct = !g_showSharePct; refreshActiveLiveHud(); reloadCurrentView(); }
    void onOpenYouTube(CCObject*) { CCApplication::sharedApplication()->openURL("https://www.youtube.com/@keilhergd"); }

    void onClearLevel(CCObject*) {
        if (g_activeLevelKey.empty()) return;
        ChokeStatsManager::get().resetLevelSession(g_activeLevelKey);
        refreshActiveLiveHud();
        reloadCurrentView();
    }

    void onClearAllAsk(CCObject*) {
        Ref<ChokeAnalyzerModal> self = this;
        geode::createQuickPopup(
            "Reiniciar Todo",
            "¿Reiniciar a <cr>cero</c> las estadísticas de esta sesión?",
            "Cancelar",
            "Reiniciar",
            [self](auto, bool btn2) {
                if (btn2 && self) {
                    ChokeStatsManager::get().clearAllStats();
                    refreshActiveLiveHud();
                    self->reloadCurrentView();
                }
            }
        );
    }

    void onModeInfo(CCObject*) {
        FLAlertLayer::create(
            "Solo Muertes en Normal",
            "Las muertes se cuentan <cr>únicamente al morir</c> en Modo Normal y se <cy>reinician a cero</c> al salir del nivel.",
            "OK"
        )->show();
    }

    void onClose(CCObject*) {
        this->removeFromParentAndCleanup(true);
    }
};

} // namespace

class $modify(ChokePlayLayer, PlayLayer) {
    struct Fields {
        std::string m_levelKey;
        bool m_countedDeathThisAttempt = false;
        int m_bestPctReached = 0;
        LiveChokeHud* m_hud = nullptr;
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();

        auto level = this->m_level;
        m_fields->m_levelKey = ChokeStatsManager::makeLevelKey(level);
        g_activeLevelKey = m_fields->m_levelKey;
        g_activeLevelName = (level && !level->m_levelName.empty()) ? std::string(level->m_levelName) : "NIVEL";

        ChokeStatsManager::get().resetLevelSession(m_fields->m_levelKey);
        m_fields->m_countedDeathThisAttempt = false;
        m_fields->m_bestPctReached = 0;

        auto hud = LiveChokeHud::create();
        if (hud) {
            hud->setID("choke-analyzer-live-hud"_spr);
            this->addChild(hud, 25);
            m_fields->m_hud = hud;
            g_liveHud = hud;
            hud->refresh();
        }
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->m_countedDeathThisAttempt = false;
        if (m_fields->m_hud) {
            g_liveHud = m_fields->m_hud;
            m_fields->m_hud->refresh();
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object == m_anticheatSpike) {
            PlayLayer::destroyPlayer(player, object);
            return;
        }

        if (!m_isPracticeMode && !m_fields->m_countedDeathThisAttempt) {
            m_fields->m_countedDeathThisAttempt = true;
            int pct = this->getCurrentPercentInt();
            bool validDeath = pct > 0 && (!g_ignoreEarlyDeaths || pct > 2);
            if (validDeath) {
                ChokeStatsManager::get().recordDeathOnly(m_fields->m_levelKey, pct);
                if (pct > m_fields->m_bestPctReached) {
                    m_fields->m_bestPctReached = pct;
                    ChokeStatsManager::get().recordNewBestMilestone(m_fields->m_levelKey, pct);
                }
            }
            if (m_fields->m_hud) {
                g_liveHud = m_fields->m_hud;
                m_fields->m_hud->refresh();
            }
        }

        PlayLayer::destroyPlayer(player, object);
    }

    void onQuit() {
        if (!m_fields->m_levelKey.empty()) {
            ChokeStatsManager::get().resetLevelSession(m_fields->m_levelKey);
        }
        if (g_liveHud == m_fields->m_hud) {
            g_liveHud = nullptr;
        }
        PlayLayer::onQuit();
    }
};

class $modify(ChokePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto pal = getCurrentPalette();

        auto menu = CCMenu::create();
        menu->setID("choke-analyzer-pause-menu"_spr);
        menu->setPosition({ 0.f, 0.f });
        this->addChild(menu, 15);

        float btnW = 104.f;
        float btnH = 24.f;

        auto glow = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        glow->setContentSize({ btnW + 4.f, btnH + 4.f });
        glow->setColor(pal.borderWhite);
        glow->setOpacity(235);

        auto blackOutline = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        blackOutline->setContentSize({ btnW, btnH });
        blackOutline->setColor(pal.borderBlack);
        blackOutline->setOpacity(255);
        blackOutline->setPosition({ (btnW + 4.f) * 0.5f, (btnH + 4.f) * 0.5f });
        glow->addChild(blackOutline, 1);

        auto bevel = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        bevel->setContentSize({ btnW - 3.f, btnH - 3.f });
        bevel->setColor(pal.accentDark);
        bevel->setOpacity(255);
        bevel->setPosition({ (btnW + 4.f) * 0.5f, (btnH + 4.f) * 0.5f - 0.8f });
        glow->addChild(bevel, 2);

        auto inner = CCScale9Sprite::create("square02b_001.png", kRoundInset);
        inner->setContentSize({ btnW - 3.f, btnH - 5.5f });
        inner->setColor(pal.accent);
        inner->setOpacity(255);
        inner->setPosition({ (btnW + 4.f) * 0.5f, (btnH + 4.f) * 0.5f + 1.0f });
        glow->addChild(inner, 3);

        auto lbl = CCLabelBMFont::create("CHOKE STATS", "bigFont.fnt");
        lbl->setScale(0.30f);
        lbl->setColor(pal.textMain);
        lbl->setPosition({ (btnW + 4.f) * 0.5f, (btnH + 4.f) * 0.5f + 1.f });
        glow->addChild(lbl, 4);

        auto openBtn = CCMenuItemSpriteExtra::create(
            glow,
            this,
            menu_selector(ChokePauseLayer::onOpenChokeModal)
        );
        openBtn->setPosition({ winSize.width - 66.f, 26.f });
        menu->addChild(openBtn);
    }

    void onOpenChokeModal(CCObject*) {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return;

        if (scene->getChildByID("choke-analyzer-modal"_spr)) return;

        auto modal = ChokeAnalyzerModal::create();
        if (modal) {
            modal->setID("choke-analyzer-modal"_spr);
            scene->addChild(modal, 999);
        }
    }
};