#pragma once

#include "Style.hpp"

#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

// The menu behind the orb button. A live orb on the left, three pages on the right.
// Everything is saved the moment it changes.
class OrbPopup : public Popup {
    enum Tab { Rewards, StyleTab, Stats, TabCount };

    // A button's background, so its color can change later.
    struct Pill {
        CCNode* node = nullptr;
        NineSlice* background = nullptr;
    };

    struct Spark {
        CCSprite* sprite;
        CCPoint velocity;
        float life;
        float scale;
    };

    Ref<GJGameLevel> m_level;
    int m_tab = Rewards;
    std::array<CCNode*, TabCount> m_pages {};
    std::array<NineSlice*, TabCount> m_tabPills {};
    std::array<CCNode*, TabCount> m_footers {};

    // The live orb
    CCNode* m_stage = nullptr;
    CCSprite* m_bigOrb = nullptr;
    CCSprite* m_rays = nullptr;
    CCSprite* m_glow = nullptr;
    NineSlice* m_rim = nullptr;
    NineSlice* m_playPill = nullptr;
    std::array<CCSprite*, 6> m_moons {};
    std::array<CCSprite*, 8> m_stars {};
    std::vector<Spark> m_sparks;
    CCLabelBMFont* m_counter = nullptr;
    CCLabelBMFont* m_jackpotTag = nullptr;
    ccColor3B m_accent { 255, 255, 255 };
    float m_time = 0.f;
    float m_angle = 0.f;
    float m_orbSize = 1.f;
    float m_kick = 0.f;
    float m_countShown = 0.f;
    int m_countDrawn = -1;
    int m_countTarget = 0;
    int m_cellShown = -1;

    // The pages
    std::array<TextInput*, orbs::ALL_AMOUNTS.size()> m_inputs {};
    std::array<CCSprite*, 9> m_swatches {};
    std::array<CCLabelBMFont*, orbs::OPTION_COUNT> m_choiceLabels {};
    CCSprite* m_swatchRing = nullptr;
    std::array<CCLabelBMFont*, 6> m_statLabels {};
    CCLabelBMFont* m_rankLabel = nullptr;
    CCLabelBMFont* m_rankNext = nullptr;
    NineSlice* m_rankBar = nullptr;

    bool init(GJGameLevel* level);
    void buildStage();
    void buildTabs();
    void buildRewards();
    void buildStyle();
    void buildStats();

    CCNode* addPage(int tab);
    CCNode* addFooter(int tab);
    void addCard(CCNode* page, CCPoint center, CCSize size);
    CCMenuItemSpriteExtra* addButton(
        CCMenu* menu, char const* text, ccColor3B color, CCPoint position, CCSize size,
        SEL_MenuHandler callback, int tag = 0, Pill* pill = nullptr
    );
    void addAmount(CCNode* page, CCMenu* menu, orbs::Amount which, char const* title, char const* frame, std::string placeholder, float y);

    void setAmount(orbs::Amount which, int amount);
    int shownAmount(orbs::Amount which);
    void step(int which, int direction);
    void refreshInputs();
    void refreshStyle();
    void refreshStats();
    void showTab(int tab);
    void burst(int count);
    void paint(int cell, ccColor3B accent);

    void update(float dt) override;

    void onTab(CCObject* sender);
    void onPreset(CCObject* sender);
    void onRandom(CCObject*);
    void onLess(CCObject* sender);
    void onMore(CCObject* sender);
    void onColor(CCObject* sender);
    void onPrevious(CCObject* sender);
    void onNext(CCObject* sender);
    void onShuffle(CCObject*);
    void onCopy(CCObject*);
    void onPaste(CCObject*);
    void onReset(CCObject*);
    void onPreview(CCObject*);

    static OrbPopup* create(GJGameLevel* level);

public:
    static void open(GJGameLevel* level);
};
