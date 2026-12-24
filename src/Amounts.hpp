#pragma once

#include <Geode/Geode.hpp>
#include <Geode/binding/GameStatsManager.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/PlayLayer.hpp>

#include <algorithm>
#include <array>

using namespace geode::prelude;

// How much each level shows. Nothing in here changes the player's real totals.
namespace orbs {
    // Mod::setSavedValue skips a 0 when nothing was saved under that name yet, but here a saved 0
    // (off) and nothing at all (automatic) mean different things.
    inline void save(std::string const& key, int64_t value) {
        Mod::get()->getSaveContainer()[key] = value;
    }


    // Share of a level's orbs that is paid out as progress; the rest is for completing it.
    constexpr float PROGRESS_SHARE = 0.8f;

    // Fewer orbs than this are easy to miss, so automatic new best amounts never go below it.
    constexpr int MIN_NEW_BEST = 10;
    constexpr int MAX_AMOUNT = 9999999;


    enum class Amount { CompleteOrbs, NewBestOrbs, Stars, Diamonds };
    constexpr std::array ALL_AMOUNTS { Amount::CompleteOrbs, Amount::NewBestOrbs, Amount::Stars, Amount::Diamonds };

    // Per-level amounts live in this mod's own save file, not in the game's save data.
    // Local levels have no usable ID, so they are told apart by name and revision.
    inline std::string saveKey(GJGameLevel* level, Amount which) {
        char const* kind = "complete";
        if (which == Amount::NewBestOrbs) kind = "best";
        if (which == Amount::Stars) kind = "stars";
        if (which == Amount::Diamonds) kind = "diamonds";
        if (level->m_levelType != GJLevelType::Editor && level->m_levelID.value() > 0) {
            return fmt::format("{}/id/{}", kind, level->m_levelID.value());
        }
        return fmt::format("{}/local/{}/{}", kind, std::string(level->m_levelName), level->m_levelRev);
    }

    // -1 means "not set for this level".
    inline int customAmount(GJGameLevel* level, Amount which) {
        auto const& saved = Mod::get()->getSaveContainerConst();
        auto value = saved.get(saveKey(level, which));
        if (!value) return -1;
        return static_cast<int>(value.unwrap().asInt().unwrapOr(-1));
    }

    inline void setCustomAmount(GJGameLevel* level, Amount which, int amount) {
        save(saveKey(level, which), std::clamp(amount, -1, MAX_AMOUNT));
    }

    // The automatic value: what a rated level is worth, or the unrated setting.
    inline int defaultWorth(GJGameLevel* level) {
        int worth = 0;
        if (level->m_stars.value() > 0) {
            worth = GameStatsManager::sharedState()->getBaseCurrencyForLevel(level);
        }
        if (worth <= 0) {
            worth = static_cast<int>(Mod::get()->getSettingValue<int64_t>("unrated-orbs"));
        }
        return worth;
    }

    inline int completeAmount(GJGameLevel* level) {
        int const custom = customAmount(level, Amount::CompleteOrbs);
        return custom >= 0 ? custom : defaultWorth(level);
    }

    inline int newBestAmount(GJGameLevel* level, int from, int to) {
        int const custom = customAmount(level, Amount::NewBestOrbs);
        if (custom >= 0) return custom;
        int const worth = completeAmount(level);
        if (worth <= 0) return 0;
        float const perPercent = worth * PROGRESS_SHARE / 100.f;
        return std::max(MIN_NEW_BEST, static_cast<int>(perPercent * to) - static_cast<int>(perPercent * from));
    }

    // Platformer levels give moons instead of stars.
    inline bool givesMoons(GJGameLevel* level) {
        return level->m_levelLength == 5;
    }

    inline int defaultStars(GJGameLevel* level) {
        if (int const stars = level->m_stars.value(); stars > 0) return stars;
        return static_cast<int>(Mod::get()->getSettingValue<int64_t>("unrated-stars"));
    }

    inline int starAmount(GJGameLevel* level) {
        int const custom = customAmount(level, Amount::Stars);
        return custom >= 0 ? custom : defaultStars(level);
    }

    // Diamonds only show up on levels where you ask for them.
    inline int diamondAmount(GJGameLevel* level) {
        return std::max(customAmount(level, Amount::Diamonds), 0);
    }

    inline bool shouldDecorateCompletion(PlayLayer* layer) {
        if (!layer || !layer->m_level) return false;
        if (!Mod::get()->getSettingValue<bool>("on-complete")) return false;
        bool const special = layer->m_isPracticeMode || layer->m_isTestMode || layer->m_isIgnoreDamageEnabled;
        return !special || Mod::get()->getSettingValue<bool>("special-runs");
    }
}
