#include "OrbPopup.hpp"

#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/CurrencyRewardLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>

#include <chrono>
#include <cmath>
#include <numbers>

using namespace orbs;

namespace {
    // Every position in this file is measured from the bottom left corner of the menu.
    constexpr float WIDTH = 420.f;
    constexpr float HEIGHT = 280.f;
    constexpr CCPoint STAGE { 75.f, 170.f };  // the middle of the big orb
    constexpr float PAGE = 280.f;             // the middle of the pages
    constexpr float ORB = 62.f;
    constexpr float TAU = 2.f * std::numbers::pi_v<float>;

    constexpr ccColor3B GREY { 105, 105, 135 };
    constexpr ccColor3B BLUE { 90, 150, 255 };
    constexpr ccColor3B GREEN { 90, 220, 90 };
    constexpr ccColor3B PURPLE { 175, 110, 255 };
    constexpr ccColor3B RED { 255, 90, 80 };

    struct Preset {
        char const* name;
        ccColor3B color;
        int orbs, newBest, stars, diamonds;  // -1 means automatic
    };

    constexpr std::array PRESETS {
        Preset { "Small", { 90, 220, 90 }, 50, -1, 2, 0 },
        Preset { "Normal", { 90, 220, 90 }, 125, -1, 4, 0 },
        Preset { "Demon", { 255, 90, 80 }, 500, -1, 10, 5 },
        Preset { "Mega", { 255, 190, 40 }, 5000, 500, 50, 100 },
        Preset { "MAX", { 255, 190, 40 }, MAX_AMOUNT, MAX_AMOUNT, MAX_AMOUNT, MAX_AMOUNT },
    };

    std::optional<std::array<int, ALL_AMOUNTS.size()>> s_copied;

    CCLabelBMFont* makeLabel(std::string const& text, char const* font, float scale, float maxWidth) {
        auto label = CCLabelBMFont::create(text.c_str(), font);
        label->limitLabelWidth(maxWidth, scale, .1f);
        return label;
    }

    void setLabel(CCLabelBMFont* label, std::string const& text, float scale, float maxWidth) {
        label->setString(text.c_str());
        label->limitLabelWidth(maxWidth, scale, .1f);
    }

    CCMenu* makeMenu(CCNode* parent) {
        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        parent->addChild(menu, 5);
        return menu;
    }

    std::string withCommas(int64_t value) {
        auto text = fmt::format("{}", value);
        for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(i, ",");
        return text;
    }

    ccColor3B hue(float turn) {
        auto channel = [turn](float offset) {
            float const k = std::fmod(offset + turn * 6.f, 6.f);
            return static_cast<GLubyte>(255.f * (1.f - .7f * std::clamp(std::min(k, 4.f - k), 0.f, 1.f)));
        };
        return { channel(5.f), channel(3.f), channel(1.f) };
    }

    float random01() {
        return static_cast<float>(std::rand()) / RAND_MAX;
    }

    // How much + and - change an amount.
    int stepFor(Amount which, int amount) {
        if (amount >= 1000000) return 1000000;
        if (amount >= 100000) return 100000;
        if (amount >= 10000) return 10000;
        if (amount >= 1000) return 1000;
        if (amount >= 100) return 25;
        return which == Amount::CompleteOrbs || which == Amount::NewBestOrbs ? 10 : 1;
    }
}

void OrbPopup::open(GJGameLevel* level) {
    // Clicking again while the menu is open (or still opening) must not stack a second one.
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!level || !scene || scene->getChildByID("orb-popup"_spr)) return;

    auto const start = std::chrono::steady_clock::now();
    log::info("Menu: opening");
    auto popup = OrbPopup::create(level);
    if (!popup) return;
    popup->setID("orb-popup"_spr);
    popup->show();
    log::info("Menu: open after {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start
    ).count());
}

OrbPopup* OrbPopup::create(GJGameLevel* level) {
    auto ret = new OrbPopup();
    if (ret->init(level)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool OrbPopup::init(GJGameLevel* level) {
    if (!level || !Popup::init(WIDTH, HEIGHT)) return false;
    m_level = level;
    if (m_bgSprite) m_bgSprite->setVisible(false);

    this->buildStage();
    this->buildTabs();
    this->showTab(Rewards);  // the other pages are built when they are first opened
    this->refreshStyle();

    m_countTarget = completeAmount(m_level);
    m_orbSize = chosen(Option::Size).value;
    this->update(0.f);
    this->scheduleUpdate();
    return true;
}

// ---- Building blocks ----

CCNode* OrbPopup::addPage(int tab) {
    auto page = CCNode::create();
    m_mainLayer->addChild(page, 4);
    m_pages[tab] = page;
    return page;
}

CCNode* OrbPopup::addFooter(int tab) {
    auto footer = CCNode::create();
    m_mainLayer->addChild(footer, 4);
    m_footers[tab] = footer;
    return footer;
}

void OrbPopup::addCard(CCNode* page, CCPoint center, CCSize size) {
    auto card = art::sliced("card.png"_spr, size);
    card->setPosition(center);
    page->addChild(card);
}

CCMenuItemSpriteExtra* OrbPopup::addButton(
    CCMenu* menu, char const* text, ccColor3B color, CCPoint position, CCSize size,
    SEL_MenuHandler callback, int tag, Pill* pill
) {
    auto node = CCNode::create();
    node->setContentSize(size);
    node->setAnchorPoint({ .5f, .5f });
    CCPoint const middle { size.width / 2, size.height / 2 };

    auto background = art::sliced("button.png"_spr, size);
    background->setColor(color);
    background->setPosition(middle);
    node->addChild(background);

    auto label = makeLabel(text, "bigFont.fnt", size.height / 52.f, size.width - 10.f);
    label->setPosition(middle + CCPoint { 0.f, 1.5f });
    node->addChild(label, 1);

    auto button = CCMenuItemSpriteExtra::create(node, this, callback);
    button->setTag(tag);
    button->setPosition(position);
    menu->addChild(button);
    if (pill) *pill = { node, background };
    return button;
}

// ---- The live orb ----

void OrbPopup::buildStage() {
    m_rim = art::sliced("rim.png"_spr, { WIDTH + 26.f, HEIGHT + 26.f });
    m_rim->setPosition({ WIDTH / 2, HEIGHT / 2 });
    m_mainLayer->addChild(m_rim, -1);

    auto panel = art::sprite("panel.png"_spr);
    panel->setPosition({ WIDTH / 2, HEIGHT / 2 });
    m_mainLayer->addChild(panel, 0);

    // Twinkling stars behind the orb.
    for (size_t i = 0; i < m_stars.size(); ++i) {
        auto star = art::sprite("glow.png"_spr);
        star->setPosition({ 22.f + random01() * 106.f, 100.f + random01() * 130.f });
        star->setScale(.06f + random01() * .08f);
        m_mainLayer->addChild(star, 1);
        m_stars[i] = star;
    }

    m_stage = CCNode::create();
    m_stage->setPosition(STAGE);
    m_mainLayer->addChild(m_stage, 2);

    ccBlendFunc const additive { GL_SRC_ALPHA, GL_ONE };
    m_rays = art::sprite("rays.png"_spr);
    m_rays->setScale(.8f);
    m_rays->setOpacity(110);
    m_rays->setBlendFunc(additive);
    m_stage->addChild(m_rays, 0);

    m_glow = art::sprite("glow.png"_spr);
    m_glow->setBlendFunc(additive);
    m_stage->addChild(m_glow, 1);

    m_bigOrb = art::orb(0, ORB);
    m_stage->addChild(m_bigOrb, 10);

    for (auto& moon : m_moons) {
        moon = art::flyingOrb(0, 11.f);
        m_stage->addChild(moon, 5);
    }

    auto title = makeLabel("Orb Studio", "goldFont.fnt", .62f, 112.f);
    title->setPosition({ STAGE.x, HEIGHT - 24.f });
    m_mainLayer->addChild(title, 3);

    std::string const levelName = m_level->m_levelName;
    auto name = makeLabel(levelName.empty() ? "Unnamed" : levelName, "bigFont.fnt", .28f, 112.f);
    name->setPosition({ STAGE.x, HEIGHT - 40.f });
    name->setOpacity(170);
    m_mainLayer->addChild(name, 3);

    m_counter = makeLabel("0", "bigFont.fnt", .6f, 112.f);
    m_counter->setPosition({ STAGE.x, 98.f });
    m_mainLayer->addChild(m_counter, 3);

    auto caption = makeLabel("orbs on this level", "chatFont.fnt", .5f, 112.f);
    caption->setPosition({ STAGE.x, 82.f });
    caption->setOpacity(170);
    m_mainLayer->addChild(caption, 3);

    m_jackpotTag = makeLabel("x10 jackpots on", "goldFont.fnt", .35f, 112.f);
    m_jackpotTag->setPosition({ STAGE.x, 69.f });
    m_mainLayer->addChild(m_jackpotTag, 3);

    Pill play;
    this->addButton(
        m_buttonMenu, "Preview", GREEN, { STAGE.x, 43.f }, { 108.f, 34.f }, menu_selector(OrbPopup::onPreview), 0, &play
    );
    m_playPill = play.background;

    // The big orb is a button too. It is invisible, because the real one keeps moving.
    auto area = CCNode::create();
    area->setContentSize({ 70.f, 70.f });
    area->setAnchorPoint({ .5f, .5f });
    auto orbButton = CCMenuItemSpriteExtra::create(area, this, menu_selector(OrbPopup::onPreview));
    orbButton->setPosition(STAGE);
    m_buttonMenu->addChild(orbButton);
}

void OrbPopup::buildTabs() {
    char const* names[] = { "Rewards", "Style", "Stats" };
    for (int i = 0; i < TabCount; ++i) {
        Pill pill;
        this->addButton(
            m_buttonMenu, names[i], GREY, { PAGE + (i - 1) * 86.f, HEIGHT - 24.f }, { 82.f, 26.f },
            menu_selector(OrbPopup::onTab), i, &pill
        );
        m_tabPills[i] = pill.background;
    }
}

// ---- Rewards ----

void OrbPopup::addAmount(
    CCNode* page, CCMenu* menu, Amount which, char const* title, char const* frame, std::string placeholder, float y
) {
    this->addCard(page, { PAGE, y }, { 256.f, 33.f });

    auto icon = CCSprite::createWithSpriteFrameName(frame);
    icon->setScale(21.f / std::max(icon->getContentSize().height, 1.f));
    icon->setPosition({ PAGE - 111.f, y });
    page->addChild(icon, 1);

    auto label = makeLabel(title, "bigFont.fnt", .36f, 80.f);
    label->setAnchorPoint({ 0.f, .5f });
    label->setPosition({ PAGE - 95.f, y });
    page->addChild(label, 1);

    int const tag = static_cast<int>(which);
    this->addButton(menu, "-", BLUE, { PAGE + 1.f, y }, { 24.f, 24.f }, menu_selector(OrbPopup::onLess), tag);
    this->addButton(menu, "+", BLUE, { PAGE + 112.f, y }, { 24.f, 24.f }, menu_selector(OrbPopup::onMore), tag);

    auto input = TextInput::create(CCSize { 80.f, 24.f }, std::move(placeholder));
    input->setCommonFilter(CommonFilter::Uint);
    input->setMaxCharCount(7);
    input->setPosition({ PAGE + 56.5f, y });
    // An empty box goes back to the automatic amount.
    input->setCallback([this, which](std::string const& value) {
        this->setAmount(which, utils::numFromString<int>(value).unwrapOr(-1));
    });
    page->addChild(input, 2);
    m_inputs[static_cast<size_t>(which)] = input;
}

void OrbPopup::buildRewards() {
    auto page = this->addPage(Rewards);
    auto menu = makeMenu(page);
    bool const moons = givesMoons(m_level);

    this->addAmount(page, menu, Amount::CompleteOrbs, "Complete", "currencyOrbIcon_001.png",
        fmt::format("{}", defaultWorth(m_level)), 219.f);
    this->addAmount(page, menu, Amount::NewBestOrbs, "New Best", "currencyOrbIcon_001.png", "Auto", 183.f);
    this->addAmount(page, menu, Amount::Stars, moons ? "Moons" : "Stars",
        moons ? "GJ_bigMoon_001.png" : "GJ_bigStar_001.png", fmt::format("{}", defaultStars(m_level)), 147.f);
    this->addAmount(page, menu, Amount::Diamonds, "Diamonds", "GJ_bigDiamond_001.png", "0", 111.f);

    for (size_t i = 0; i < PRESETS.size(); ++i) {
        this->addButton(
            menu, PRESETS[i].name, PRESETS[i].color, { PAGE + (static_cast<float>(i) - 2.f) * 52.f, 78.f },
            { 49.f, 24.f }, menu_selector(OrbPopup::onPreset), static_cast<int>(i)
        );
    }

    auto hint = makeLabel("Just for looks. Empty = automatic, 0 = off.", "chatFont.fnt", .5f, 250.f);
    hint->setPosition({ PAGE, 54.f });
    hint->setOpacity(150);
    page->addChild(hint, 1);

    auto footer = makeMenu(this->addFooter(Rewards));
    this->addButton(footer, "Copy", GREY, { PAGE - 97.f, 29.f }, { 61.f, 26.f }, menu_selector(OrbPopup::onCopy));
    this->addButton(footer, "Paste", GREY, { PAGE - 32.f, 29.f }, { 61.f, 26.f }, menu_selector(OrbPopup::onPaste));
    this->addButton(footer, "Random", PURPLE, { PAGE + 33.f, 29.f }, { 61.f, 26.f }, menu_selector(OrbPopup::onRandom));
    this->addButton(footer, "Reset", RED, { PAGE + 98.f, 29.f }, { 61.f, 26.f }, menu_selector(OrbPopup::onReset));
    this->refreshInputs();
}

// ---- Style ----

void OrbPopup::buildStyle() {
    auto page = this->addPage(StyleTab);
    auto menu = makeMenu(page);

    // Colors are picked straight from the orbs.
    this->addCard(page, { PAGE, 211.f }, { 256.f, 50.f });
    auto colorName = CCLabelBMFont::create("", "bigFont.fnt");
    colorName->setPosition({ PAGE, 227.f });
    page->addChild(colorName, 1);
    m_choiceLabels[0] = colorName;

    m_swatchRing = art::sprite("ring.png"_spr);
    m_swatchRing->setScale(.8f);
    page->addChild(m_swatchRing, 6);

    for (size_t i = 0; i < m_swatches.size(); ++i) {
        auto swatch = art::orb(static_cast<int>(i), 20.f);
        m_swatches[i] = swatch;
        auto button = CCMenuItemSpriteExtra::create(swatch, this, menu_selector(OrbPopup::onColor));
        button->setTag(static_cast<int>(i));
        button->setPosition({ PAGE + (static_cast<float>(i) - 4.f) * 27.f, 205.f });
        menu->addChild(button);
    }

    for (size_t i = 1; i < OPTION_COUNT; ++i) {
        float const y = 171.f - 27.f * (static_cast<float>(i) - 1.f);
        this->addCard(page, { PAGE, y }, { 256.f, 25.f });

        auto title = makeLabel(info(static_cast<Option>(i)).title, "bigFont.fnt", .34f, 108.f);
        title->setAnchorPoint({ 0.f, .5f });
        title->setPosition({ PAGE - 119.f, y });
        page->addChild(title, 1);

        auto value = CCLabelBMFont::create("", "goldFont.fnt");
        value->setPosition({ PAGE + 57.f, y });
        page->addChild(value, 1);
        m_choiceLabels[i] = value;

        for (int side : { -1, 1 }) {
            auto arrow = art::sprite("arrow.png"_spr);
            arrow->setFlipX(side < 0);
            auto button = CCMenuItemSpriteExtra::create(
                arrow, this, side < 0 ? menu_selector(OrbPopup::onPrevious) : menu_selector(OrbPopup::onNext)
            );
            button->setTag(static_cast<int>(i));
            button->setPosition({ PAGE + 57.f + side * 56.f, y });
            menu->addChild(button);
        }
    }

    auto footer = makeMenu(this->addFooter(StyleTab));
    this->addButton(footer, "Surprise Me", PURPLE, { PAGE - 45.f, 29.f }, { 150.f, 26.f }, menu_selector(OrbPopup::onShuffle));
    this->addButton(footer, "Reset", RED, { PAGE + 83.f, 29.f }, { 90.f, 26.f }, menu_selector(OrbPopup::onReset));
    this->refreshStyle();
}

// ---- Stats ----

void OrbPopup::buildStats() {
    auto page = this->addPage(Stats);
    this->addCard(page, { PAGE, 205.f }, { 256.f, 62.f });

    auto badge = art::orb(4, 40.f);
    badge->setPosition({ PAGE - 100.f, 205.f });
    page->addChild(badge, 1);

    m_rankLabel = CCLabelBMFont::create("", "goldFont.fnt");
    m_rankLabel->setAnchorPoint({ 0.f, .5f });
    m_rankLabel->setPosition({ PAGE - 72.f, 222.f });
    page->addChild(m_rankLabel, 1);

    auto track = art::sliced("bar.png"_spr, { 190.f, 12.f });
    track->setColor({ 0, 0, 0 });
    track->setOpacity(120);
    track->setPosition({ PAGE + 23.f, 204.f });
    page->addChild(track, 1);

    m_rankBar = art::sliced("bar.png"_spr, { 12.f, 12.f });
    m_rankBar->setAnchorPoint({ 0.f, .5f });
    m_rankBar->setPosition({ PAGE - 72.f, 204.f });
    page->addChild(m_rankBar, 2);

    m_rankNext = CCLabelBMFont::create("", "chatFont.fnt");
    m_rankNext->setAnchorPoint({ 0.f, .5f });
    m_rankNext->setPosition({ PAGE - 72.f, 187.f });
    m_rankNext->setOpacity(180);
    page->addChild(m_rankNext, 1);

    char const* titles[] = { "Orbs Shown", "Stars Shown", "Levels Beaten", "New Bests", "Jackpots", "Biggest Burst" };
    for (size_t i = 0; i < m_statLabels.size(); ++i) {
        CCPoint const center { PAGE + (static_cast<float>(i % 3) - 1.f) * 86.5f, i < 3 ? 141.f : 87.f };
        this->addCard(page, center, { 83.f, 50.f });
        auto title = makeLabel(titles[i], "bigFont.fnt", .27f, 75.f);
        title->setPosition(center + CCPoint { 0.f, 13.f });
        title->setOpacity(180);
        page->addChild(title, 1);
        m_statLabels[i] = CCLabelBMFont::create("0", "goldFont.fnt");
        m_statLabels[i]->setPosition(center + CCPoint { 0.f, -7.f });
        page->addChild(m_statLabels[i], 1);
    }

    auto hint = makeLabel("Everything this mod has shown you so far.", "chatFont.fnt", .5f, 250.f);
    hint->setPosition({ PAGE, 40.f });
    hint->setOpacity(150);
    page->addChild(hint, 1);
}

// ---- Keeping the screen up to date ----

void OrbPopup::setAmount(Amount which, int amount) {
    setCustomAmount(m_level, which, amount);
    m_countTarget = completeAmount(m_level);
}

int OrbPopup::shownAmount(Amount which) {
    switch (which) {
        case Amount::CompleteOrbs: return completeAmount(m_level);
        case Amount::Stars: return starAmount(m_level);
        case Amount::Diamonds: return diamondAmount(m_level);
        default: return std::max(customAmount(m_level, which), 0);
    }
}

void OrbPopup::step(int which, int direction) {
    auto const amount = static_cast<Amount>(which);
    int const now = this->shownAmount(amount);
    // Going down from exactly 1,000 uses the smaller step below it.
    int const size = stepFor(amount, direction < 0 ? std::max(now - 1, 0) : now);
    this->setAmount(amount, std::clamp(now + direction * size, 0, MAX_AMOUNT));
    this->refreshInputs();
    m_kick = .5f;
}

void OrbPopup::refreshInputs() {
    for (auto which : ALL_AMOUNTS) {
        int const amount = customAmount(m_level, which);
        m_inputs[static_cast<size_t>(which)]->setString(amount >= 0 ? fmt::format("{}", amount) : "");
    }
}

void OrbPopup::refreshStyle() {
    m_jackpotTag->setVisible(chosen(Option::Jackpot).value > 0.f);
    if (!m_pages[StyleTab]) return;
    for (size_t i = 0; i < OPTION_COUNT; ++i) {
        auto const& choice = chosen(static_cast<Option>(i));
        setLabel(m_choiceLabels[i], choice.name, i == 0 ? .38f : .5f, i == 0 ? 200.f : 88.f);
        if (i == 0) m_choiceLabels[i]->setColor(choice.color);
    }
    m_swatchRing->setPosition({ PAGE + (static_cast<float>(pick(Option::Color)) - 4.f) * 27.f, 205.f });
}

void OrbPopup::refreshStats() {
    auto const total = getStat(Stat::Orbs);
    auto const rank = rankFor(total);
    setLabel(m_rankLabel, RANKS[rank].name, .6f, 185.f);

    float progress = 1.f;
    std::string next = "Highest rank reached!";
    if (rank + 1 < RANKS.size()) {
        auto const& goal = RANKS[rank + 1];
        progress = static_cast<float>(total - RANKS[rank].from) / static_cast<float>(goal.from - RANKS[rank].from);
        next = fmt::format("{} more orbs to {}", withCommas(goal.from - total), goal.name);
    }
    m_rankBar->setContentSize({ 12.f + 178.f * std::clamp(progress, 0.f, 1.f), 12.f });
    setLabel(m_rankNext, next, .5f, 185.f);

    for (size_t i = 0; i < m_statLabels.size(); ++i) {
        setLabel(m_statLabels[i], withCommas(getStat(static_cast<Stat>(i))), .5f, 74.f);
    }
}

void OrbPopup::showTab(int tab) {
    if (!m_pages[tab]) {
        log::info("Menu: building tab {}", tab);
        if (tab == Rewards) this->buildRewards();
        else if (tab == StyleTab) this->buildStyle();
        else this->buildStats();
    }
    m_tab = tab;
    for (int i = 0; i < TabCount; ++i) {
        if (m_pages[i]) m_pages[i]->setVisible(i == tab);
        if (m_footers[i]) m_footers[i]->setVisible(i == tab);
        m_tabPills[i]->setColor(i == tab ? m_accent : GREY);
    }
    if (tab == Stats) this->refreshStats();
}

// ---- Animation ----

// Little orbs that fly out of the big one.
void OrbPopup::burst(int count) {
    m_kick = 1.f;
    for (int i = 0; i < count && m_sparks.size() < 40; ++i) {
        float const angle = random01() * TAU;
        float const speed = 60.f + random01() * 90.f;
        auto sprite = art::flyingOrb(orbCell(i), 6.f + random01() * 8.f);
        m_stage->addChild(sprite, 8);
        m_sparks.push_back({ sprite, { std::cos(angle) * speed, std::sin(angle) * speed }, .5f + random01() * .4f, sprite->getScale() });
    }
}

// Gives the whole menu the color of the orb.
void OrbPopup::paint(int cell, ccColor3B accent) {
    if (cell != m_cellShown) {
        m_cellShown = cell;
        if (auto sheet = art::orbs()) art::showCell(m_bigOrb, sheet, cell);
        for (size_t i = 0; i < m_moons.size(); ++i) {
            art::setFlying(m_moons[i], cell == art::RAINBOW_CELL ? art::RAINBOW_ORDER[i] : cell);
        }
    }
    if (accent.r == m_accent.r && accent.g == m_accent.g && accent.b == m_accent.b) return;
    m_accent = accent;
    m_rim->setColor(accent);
    m_rays->setColor(accent);
    m_glow->setColor(accent);
    m_tabPills[m_tab]->setColor(accent);
    if (m_swatchRing) m_swatchRing->setColor(accent);
    if (m_rankBar) m_rankBar->setColor(accent);
}

void OrbPopup::update(float dt) {
    dt = std::min(dt, .05f);
    m_time += dt;

    int const color = pick(Option::Color);
    this->paint(color, color == art::RAINBOW_CELL ? hue(std::fmod(m_time * .15f, 1.f)) : cellColor(color));

    // The big orb floats, and changes size smoothly. Clicks make it jump.
    m_kick = std::max(m_kick - dt * 3.f, 0.f);
    float const size = std::clamp(chosen(Option::Size).value, .6f, 1.45f);
    m_orbSize += (size - m_orbSize) * std::min(dt * 8.f, 1.f);
    float const wobble = 1.f + .03f * std::sin(m_time * 2.4f) + .22f * std::sin(m_kick * TAU / 2.f);
    float const cell = std::max(m_bigOrb->getContentSize().width, 1.f) * art::ORB_IN_CELL;
    m_bigOrb->setScale(ORB / cell * (.55f + .45f * m_orbSize) * wobble);
    m_bigOrb->setPosition({ 0.f, 3.f * std::sin(m_time * 1.7f) });
    m_glow->setScale(2.f * wobble);
    m_rays->setRotation(m_time * 14.f);
    if (color == art::RAINBOW_CELL) m_bigOrb->setRotation(m_time * 50.f);
    else m_bigOrb->setRotation(0.f);

    // Small orbs circle it, in front and behind. The Speed style sets how fast.
    m_angle = std::fmod(m_angle + dt * 1.3f / chosen(Option::Speed).value, TAU);
    for (size_t i = 0; i < m_moons.size(); ++i) {
        float const angle = m_angle + TAU * static_cast<float>(i) / static_cast<float>(m_moons.size());
        float const depth = std::sin(angle);
        auto moon = m_moons[i];
        moon->setPosition({ std::cos(angle) * 54.f, -depth * 15.f + 6.f * std::cos(angle) });
        moon->setScale(11.f / cell * (1.f + .3f * depth));
        int const order = depth > 0.f ? 12 : 5;
        if (moon->getZOrder() != order) m_stage->reorderChild(moon, order);
    }

    for (size_t i = 0; i < m_stars.size(); ++i) {
        float const shine = .5f + .5f * std::sin(m_time * (1.f + .35f * static_cast<float>(i)) + static_cast<float>(i) * 2.f);
        m_stars[i]->setOpacity(static_cast<GLubyte>(40.f + 200.f * shine));
    }

    for (size_t i = 0; i < m_sparks.size();) {
        auto& spark = m_sparks[i];
        spark.life -= dt;
        if (spark.life <= 0.f) {
            spark.sprite->removeFromParentAndCleanup(true);
            spark = m_sparks.back();
            m_sparks.pop_back();
            continue;
        }
        spark.velocity.y -= 160.f * dt;
        spark.sprite->setPosition(spark.sprite->getPosition() + spark.velocity * dt);
        spark.sprite->setScale(spark.scale * std::min(spark.life * 4.f, 1.f));
        ++i;
    }

    // The number rolls to its new value.
    float const target = static_cast<float>(m_countTarget);
    m_countShown += (target - m_countShown) * std::min(dt * 9.f, 1.f);
    int const drawn = std::abs(target - m_countShown) < 1.f ? m_countTarget : static_cast<int>(m_countShown);
    if (drawn != m_countDrawn) {
        m_countDrawn = drawn;
        setLabel(m_counter, withCommas(drawn), .6f, 112.f);
    }
}

// ---- Buttons ----

void OrbPopup::onTab(CCObject* sender) {
    this->showTab(sender->getTag());
}

void OrbPopup::onPreset(CCObject* sender) {
    auto const& preset = PRESETS[sender->getTag()];
    this->setAmount(Amount::CompleteOrbs, preset.orbs);
    this->setAmount(Amount::NewBestOrbs, preset.newBest);
    this->setAmount(Amount::Stars, preset.stars);
    this->setAmount(Amount::Diamonds, preset.diamonds);
    this->refreshInputs();
    this->burst(8 + 4 * sender->getTag());
}

void OrbPopup::onRandom(CCObject*) {
    this->setAmount(Amount::CompleteOrbs, 10 + std::rand() % 2991);
    this->setAmount(Amount::NewBestOrbs, 10 + std::rand() % 491);
    this->setAmount(Amount::Stars, 1 + std::rand() % 50);
    this->setAmount(Amount::Diamonds, std::rand() % 51);
    this->refreshInputs();
    this->burst(12);
}

void OrbPopup::onLess(CCObject* sender) {
    this->step(sender->getTag(), -1);
}

void OrbPopup::onMore(CCObject* sender) {
    this->step(sender->getTag(), 1);
}

void OrbPopup::onColor(CCObject* sender) {
    setPick(Option::Color, sender->getTag());
    this->refreshStyle();
    this->burst(14);
}

void OrbPopup::onPrevious(CCObject* sender) {
    auto const option = static_cast<Option>(sender->getTag());
    setPick(option, pick(option) - 1);
    this->refreshStyle();
}

void OrbPopup::onNext(CCObject* sender) {
    auto const option = static_cast<Option>(sender->getTag());
    setPick(option, pick(option) + 1);
    this->refreshStyle();
}

void OrbPopup::onShuffle(CCObject*) {
    // Looks only. Jackpots and mid-level orbs change what happens in a level, so they stay.
    for (auto option : { Option::Color, Option::Size, Option::Speed, Option::Sound }) {
        setPick(option, std::rand() % static_cast<int>(info(option).choices.size()));
    }
    this->refreshStyle();
    this->burst(18);
}

void OrbPopup::onCopy(CCObject*) {
    s_copied.emplace();
    for (auto which : ALL_AMOUNTS) (*s_copied)[static_cast<size_t>(which)] = customAmount(m_level, which);
    Notification::create("Copied this level's rewards", NotificationIcon::Success)->show();
}

void OrbPopup::onPaste(CCObject*) {
    if (!s_copied) {
        Notification::create("Copy a level's rewards first", NotificationIcon::Info)->show();
        return;
    }
    for (auto which : ALL_AMOUNTS) this->setAmount(which, (*s_copied)[static_cast<size_t>(which)]);
    this->refreshInputs();
    this->burst(8);
}

void OrbPopup::onReset(CCObject*) {
    if (m_tab == StyleTab) {
        for (size_t i = 0; i < OPTION_COUNT; ++i) {
            auto const option = static_cast<Option>(i);
            setPick(option, info(option).fallback);
        }
        this->refreshStyle();
        return;
    }
    for (auto which : ALL_AMOUNTS) this->setAmount(which, -1);
    this->refreshInputs();
}

void OrbPopup::onPreview(CCObject*) {
    int const orbCount = completeAmount(m_level);
    int const stars = starAmount(m_level);
    int const diamonds = diamondAmount(m_level);
    bool const moons = givesMoons(m_level);
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    this->burst(10);
    if (orbCount + stars + diamonds <= 0 || !scene) return;

    // Never stack two previews.
    if (auto old = scene->getChildByID("preview"_spr)) old->removeFromParent();

    auto const size = CCDirector::sharedDirector()->getWinSize();
    s_previewing = true;
    auto reward = CurrencyRewardLayer::create(
        orbCount, moons ? 0 : stars, moons ? stars : 0, diamonds,
        CurrencySpriteType::Icon, 0, CurrencySpriteType::Icon, 0,
        { size.width / 2, size.height / 2 }, CurrencyRewardType::Default, 0.f, 1.f
    );
    s_previewing = false;
    if (!reward) return;
    reward->setID("preview"_spr);
    scene->addChild(reward, 10000);
    FMODAudioEngine::sharedEngine()->playEffect(orbCount > 0 ? "magicExplosion.ogg" : "gold02.ogg");
    log::info("Preview with {} orbs, {} stars, {} diamonds", orbCount, stars, diamonds);
}
