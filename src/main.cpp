#include "OrbPopup.hpp"
#include "Style.hpp"

#include <Geode/binding/CurrencyRewardLayer.hpp>
#include <Geode/binding/CurrencySprite.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/modify/CurrencyRewardLayer.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>

#include <cmath>

using namespace orbs;

// Real orbs are credited in one place only: GameStatsManager::awardCurrencyForLevel.
// This mod never calls or hooks it, nor anything that credits stars. It only changes the "how many
// should I draw" numbers that the game hands to its own reward animation, and only when they are 0.

namespace {
    // Tag the game gives to the delayed "restart after death" action.
    constexpr int RETRY_ACTION_TAG = 16;

    // Above this, the game would hand out the extra orbs one by one and keep growing the sprites.
    constexpr int BIG_BURST = 2000;
    constexpr int BIG_BURST_DRAWN = 500;

    // Lends the end screen display amounts for one call, then puts the exact old values back.
    // m_orbs and m_diamonds are per-attempt scratch data, not the player's balance. The star count
    // is read straight from the level, and real stars are credited long before this point.
    class ScopedDisplay {
        PlayLayer* m_layer = nullptr;
        GJGameLevel* m_level = nullptr;
        int m_orbs = 0, m_stars = 0, m_diamonds = 0;
        int m_previousOrbs = 0, m_previousDiamonds = 0;
        decltype(GJGameLevel::m_stars) m_previousStars;

    public:
        ScopedDisplay(PlayLayer* layer, int multiplier) {
            if (!shouldDecorateCompletion(layer)) return;
            m_layer = layer;
            m_level = layer->m_level;

            // Anything the game is already paying out for real is left alone.
            // Work everything out first: automatic orbs depend on the real star count.
            if (layer->m_orbs <= 0) m_orbs = multiplied(completeAmount(m_level), multiplier);
            if (layer->m_diamonds <= 0) m_diamonds = diamondAmount(m_level);
            if (!layer->m_endLayerStars) m_stars = starAmount(m_level);

            if (m_orbs > 0) {
                m_previousOrbs = layer->m_orbs;
                layer->m_orbs = m_orbs;
            }
            if (m_diamonds > 0) {
                m_previousDiamonds = layer->m_diamonds;
                layer->m_diamonds = m_diamonds;
            }
            if (m_stars > 0) {
                m_previousStars = m_level->m_stars;
                m_level->m_stars = m_stars;
                layer->m_endLayerStars = true;
            }
        }

        ~ScopedDisplay() {
            if (!m_layer) return;
            if (m_orbs > 0) m_layer->m_orbs = m_previousOrbs;
            if (m_diamonds > 0) m_layer->m_diamonds = m_previousDiamonds;
            if (m_stars > 0) {
                m_level->m_stars = m_previousStars;
                m_layer->m_endLayerStars = false;
            }
        }

        ScopedDisplay(ScopedDisplay const&) = delete;
        ScopedDisplay& operator=(ScopedDisplay const&) = delete;

        // What this mod added. 0 for anything the game did itself.
        int orbs() const { return m_orbs; }
        int stars() const { return m_stars; }
    };

    void showJackpot(CCNode* parent, float delay) {
        addStat(Stat::Jackpots, 1);
        auto const size = CCDirector::sharedDirector()->getWinSize();
        auto label = CCLabelBMFont::create("JACKPOT! x10", "goldFont.fnt");
        label->setPosition({ size.width / 2, size.height * .22f });
        label->setScale(0.f);
        label->runAction(CCSequence::create(
            CCDelayTime::create(delay),
            CCEaseElasticOut::create(CCScaleTo::create(.6f, 1.1f), .6f),
            CCDelayTime::create(1.2f),
            CCEaseIn::create(CCScaleTo::create(.2f, 0.f), 2.f),
            CCCallFunc::create(label, callfunc_selector(CCNode::removeMeAndCleanup)),
            nullptr
        ));
        parent->addChild(label, 1100);
        FMODAudioEngine::sharedEngine()->playEffect("secretKey.ogg");
    }
}

class $modify(CosmeticPlayLayer, PlayLayer) {
    struct Fields {
        bool m_dying = false;           // inside destroyPlayer
        bool m_popupShown = false;      // the game called showNewBest for this death
        bool m_cosmeticShown = false;   // the orbs on screen came from this mod
        bool m_waitForReward = false;   // the retry should wait for our animation
        int m_bestBefore = 0;
        int m_multiplier = 1;           // 10 when this death hit a jackpot
        int m_lastPercent = -1;
        int m_milestone = 0;            // how many mid-level bursts this attempt has passed
    };

    // Compares the saved best before and after the game handled the death,
    // so the game itself decides what counts as a new best.
    bool isNewBest() {
        return !m_isPracticeMode
            && !m_isPlatformer
            && m_level->m_normalPercent.value() > m_fields->m_bestBefore;
    }

    int cosmeticAmount() {
        return multiplied(
            newBestAmount(m_level, m_fields->m_bestBefore, m_level->m_normalPercent.value()),
            m_fields->m_multiplier
        );
    }

    CurrencyRewardLayer* findRewardLayer() {
        auto children = this->getChildren();
        if (!children) return nullptr;
        for (int i = static_cast<int>(children->count()) - 1; i >= 0; --i) {
            auto child = static_cast<CCNode*>(children->objectAtIndex(i));
            if (auto reward = typeinfo_cast<CurrencyRewardLayer*>(child)) return reward;
        }
        return nullptr;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (!m_level || !Mod::get()->getSettingValue<bool>("on-new-best")) {
            return PlayLayer::destroyPlayer(player, object);
        }

        auto fields = m_fields.self();
        fields->m_bestBefore = m_level->m_normalPercent.value();
        fields->m_popupShown = false;
        fields->m_waitForReward = false;
        fields->m_multiplier = rollMultiplier();
        fields->m_cosmeticShown = false;
        fields->m_dying = true;

        PlayLayer::destroyPlayer(player, object);

        fields->m_dying = false;

        if (this->isNewBest()) {
            log::info("New best {}% -> {}%, display amount {}, game popup: {}",
                fields->m_bestBefore, m_level->m_normalPercent.value(), this->cosmeticAmount(), fields->m_popupShown);
        }

        if (fields->m_waitForReward) {
            this->holdRetryUntilRewardEnds();
        }
        else if (!fields->m_popupShown && this->isNewBest() && this->cosmeticAmount() > 0) {
            // With auto-retry off, the game skips the popup when there are no orbs to show.
            // noRetry = true: the retry menu is already on its way, so nothing should restart.
            PlayLayer::showNewBest(false, this->cosmeticAmount(), 0, false, true, false);
            fields->m_cosmeticShown = true;
        }

        if (this->isNewBest()) addStat(Stat::NewBests, 1);
        if (fields->m_cosmeticShown) {
            recordOrbs(this->cosmeticAmount());
            if (fields->m_multiplier > 1) showJackpot(this, 0.f);
        }
    }

    void showNewBest(bool newReward, int orbs, int diamonds, bool demonKey, bool noRetry, bool noTitle) {
        auto fields = m_fields.self();
        if (fields->m_dying) {
            fields->m_popupShown = true;
            if (orbs <= 0 && this->isNewBest()) {
                orbs = this->cosmeticAmount();
                fields->m_cosmeticShown = orbs > 0;
                // With diamonds, the game already makes the retry wait by itself.
                fields->m_waitForReward = orbs > 0 && !noRetry && diamonds <= 0;
            }
        }
        PlayLayer::showNewBest(newReward, orbs, diamonds, demonKey, noRetry, noTitle);
    }

    // When a death pays out real orbs, the game drops its retry timer and restarts when the
    // reward animation reports that it is done. It saw 0 orbs here, so do the same for it.
    void holdRetryUntilRewardEnds() {
        auto reward = this->findRewardLayer();
        if (!reward) return;

        if (reward->m_delegate && this->getActionByTag(RETRY_ACTION_TAG)) {
            this->stopActionByTag(RETRY_ACTION_TAG);
        }
        else {
            // No timer to replace. Make sure the animation can't trigger a restart later on.
            reward->m_delegate = nullptr;
        }
    }

    // Optional small bursts while playing. They have no delegate, so they can't restart the level.
    void checkMilestone() {
        int const step = static_cast<int>(chosen(Option::Milestones).value);
        if (step <= 0 || !m_level || m_isPlatformer || m_playerDied || m_hasCompletedLevel) return;

        auto fields = m_fields.self();
        int const percent = static_cast<int>(this->getCurrentPercent());
        bool const newAttempt = fields->m_lastPercent < 0 || percent < fields->m_lastPercent;
        fields->m_lastPercent = percent;
        if (newAttempt) {
            // Starting from a start position doesn't count as passing everything before it.
            fields->m_milestone = percent / step;
            return;
        }
        if (percent / step <= fields->m_milestone) return;
        fields->m_milestone = percent / step;

        int const worth = completeAmount(m_level);
        if (percent >= 100 || worth <= 0 || this->findRewardLayer()) return;

        int const amount = std::clamp(worth / 10, 10, 500);
        auto const size = CCDirector::sharedDirector()->getWinSize();
        auto reward = CurrencyRewardLayer::create(
            amount, 0, 0, 0, CurrencySpriteType::Icon, 0, CurrencySpriteType::Icon, 0,
            { size.width / 2, size.height * .75f }, CurrencyRewardType::Default, 0.f, .7f
        );
        if (!reward) return;
        this->addChild(reward, 100);
        recordOrbs(amount);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        this->checkMilestone();
    }
};

class $modify(CosmeticEndLevelLayer, EndLevelLayer) {
    struct Fields {
        int m_multiplier = 0;  // rolled once, so the layout and the animation agree
    };

    int multiplier() {
        if (m_fields->m_multiplier == 0) m_fields->m_multiplier = rollMultiplier();
        return m_fields->m_multiplier;
    }

    // Lays out the end screen, and makes room for the icons of everything there is to show.
    void customSetup() {
        ScopedDisplay display(m_playLayer, this->multiplier());
        EndLevelLayer::customSetup();
    }

    // Starts the star, coin, orb and diamond effects.
    void showLayer(bool instant) {
        ScopedDisplay display(m_playLayer, this->multiplier());
        if (m_playLayer && m_playLayer->m_level) {
            log::info("End screen shown with {} orbs, {} stars, {} diamonds", m_playLayer->m_orbs,
                m_playLayer->m_endLayerStars ? m_playLayer->m_level->m_stars.value() : 0, m_playLayer->m_diamonds);
        }
        EndLevelLayer::showLayer(instant);

        if (!shouldDecorateCompletion(m_playLayer)) return;
        addStat(Stat::Completions, 1);
        addStat(Stat::Stars, display.stars());
        recordOrbs(display.orbs());
        if (display.orbs() > 0 && this->multiplier() > 1) showJackpot(this, .9f);
    }

    // The game shrinks a long orb number to fit, but not a long star number.
    void playStarEffect(float duration) {
        auto before = m_mainLayer ? m_mainLayer->getChildrenCount() : 0;
        EndLevelLayer::playStarEffect(duration);
        if (!m_mainLayer || m_mainLayer->getChildrenCount() <= before) return;

        auto added = static_cast<CCNode*>(m_mainLayer->getChildren()->lastObject());
        for (auto label : CCArrayExt<CCNode*>(added->getChildren())) {
            if (auto font = typeinfo_cast<CCLabelBMFont*>(label)) font->limitLabelWidth(40.f, .66f, 0.f);
        }
    }
};

class $modify(CosmeticRewardLayer, CurrencyRewardLayer) {
    // Counters normally run from (total - amount) up to the total. When more is drawn than the
    // player owns, that would start below zero, so start at zero instead.
    static void keepAboveZero(CCLabelBMFont* label, int& count) {
        if (!label || count >= 0) return;
        count = 0;
        label->setString("0");
    }

    bool init(
        int orbs, int stars, int moons, int diamonds, CurrencySpriteType demonKey, int keyCount,
        CurrencySpriteType shardType, int shardsCount, CCPoint position,
        CurrencyRewardType rewardType, float yOffset, float time
    ) {
        bool const styled = styleApplies();
        if (styled) time *= chosen(Option::Speed).value;

        if (!CurrencyRewardLayer::init(
            orbs, stars, moons, diamonds, demonKey, keyCount,
            shardType, shardsCount, position, rewardType, yOffset, time
        )) return false;

        keepAboveZero(m_orbsLabel, m_orbs);
        keepAboveZero(m_starsLabel, m_stars);
        keepAboveZero(m_moonsLabel, m_moons);
        keepAboveZero(m_diamondsLabel, m_diamonds);

        if (!styled) return true;
        if (pick(Option::Color) != 0 && m_orbsLabel && m_orbsSprite) {
            if (auto sheet = art::orbs()) {
                m_orbsSprite->stopAllActions();  // it normally pulses between two blues
                m_orbsSprite->setColor({ 255, 255, 255 });
                art::recolor(m_orbsSprite, sheet, pick(Option::Color));
                m_orbsLabel->setColor(chosen(Option::Color).color);
            }
        }
        if (auto sound = extraSound()) FMODAudioEngine::sharedEngine()->playEffect(sound);
        return true;
    }

    // The game draws its orbs in one batch that can only hold its own picture. Orbs with another
    // color move to a plain node at the same spot. The game keeps steering them as before.
    CCNode* coloredOrbs() {
        if (auto node = this->getChildByID("colored-orbs"_spr)) return node;
        auto node = CCNode::create();
        node->setID("colored-orbs"_spr);
        node->setPosition(m_orbBatchNode->getPosition());
        this->addChild(node, m_orbBatchNode->getZOrder());
        return node;
    }

    static void colorTrail(CCParticleSystem* trail, ccColor3B color) {
        // Called directly instead of through the class table, so the game's own version always runs.
        trail->CCParticleSystem::setStartColor({ color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f });
        trail->CCParticleSystem::setEndColor({ color.r / 400.f, color.g / 400.f, color.b / 400.f, 1.f });
    }

    void createObjectsFull(CurrencySpriteType type, int count, CCSprite* sprite, CCPoint position, float time) {
        // Draws a huge amount as a normal big burst, and splits the rest of the number evenly over
        // the flying sprites. The counter still ends on the right total, without a freeze.
        int const drawn = count > BIG_BURST ? BIG_BURST_DRAWN : count;
        int const before = m_objects ? static_cast<int>(m_objects->count()) : 0;
        CurrencyRewardLayer::createObjectsFull(type, drawn, sprite, position, time);
        int const made = (m_objects ? static_cast<int>(m_objects->count()) : 0) - before;
        if (made <= 0) return;

        int const extra = count - drawn;
        bool const styled = styleApplies();
        bool const resized = styled && pick(Option::Size) != info(Option::Size).fallback;
        auto sheet = styled && type == CurrencySpriteType::Orb && pick(Option::Color) != 0 && m_orbBatchNode
            ? art::texture("flying.png"_spr) : nullptr;
        if (extra == 0 && !sheet && !resized) return;

        auto home = sheet ? this->coloredOrbs() : nullptr;
        for (int i = 0; i < made; ++i) {
            // Kept alive while it moves from one parent to the other.
            Ref<CurrencySprite> object = static_cast<CurrencySprite*>(m_objects->objectAtIndex(before + i));
            object->m_count += extra / made + (i < extra % made ? 1 : 0);
            if (sheet) {
                int const cell = orbCell(i);
                object->removeFromParentAndCleanup(false);
                art::recolor(object, sheet, cell);
                art::setBloom(object, cell);
                home->addChild(object);
                if (object->m_particleSystem) colorTrail(object->m_particleSystem, cellColor(cell));
            }
            if (resized) object->setScale(object->getScale() * chosen(Option::Size).value);
        }
    }
};

// Puts the orb button beside the back button.
static void addOrbButton(CCLayer* layer, SEL_MenuHandler callback) {
    auto sprite = CircleButtonSprite::createWithSpriteFrameName(
        "currencyOrbIcon_001.png", 1.f, CircleBaseColor::Green, CircleBaseSize::Small
    );
    if (!sprite) return;
    auto button = CCMenuItemSpriteExtra::create(sprite, layer, callback);
    button->setID("orb-button"_spr);

    // The Node IDs mod gives this menu a layout made for extra buttons. Use it when it's there.
    if (auto menu = layer->getChildByID("back-menu"); menu && menu->getLayout()) {
        menu->addChild(button);
        menu->updateLayout();
        return;
    }
    auto menu = CCMenu::create();
    menu->setID("orb-menu"_spr);
    menu->setPosition({ 75.f, CCDirector::sharedDirector()->getWinSize().height - 25.f });
    menu->addChild(button);
    layer->addChild(menu, 10);
}

class $modify(CosmeticLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        addOrbButton(this, menu_selector(CosmeticLevelInfoLayer::onOrbs));
        return true;
    }

    void onOrbs(CCObject*) {
        OrbPopup::open(m_level);
    }
};

class $modify(CosmeticEditLevelLayer, EditLevelLayer) {
    bool init(GJGameLevel* level) {
        if (!EditLevelLayer::init(level)) return false;
        addOrbButton(this, menu_selector(CosmeticEditLevelLayer::onOrbs));
        return true;
    }

    void onOrbs(CCObject*) {
        OrbPopup::open(m_level);
    }
};
