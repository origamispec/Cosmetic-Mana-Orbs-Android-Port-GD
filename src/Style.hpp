#pragma once

#include "Amounts.hpp"
#include "Art.hpp"

#include <cstdlib>

// Looks and extras that apply to every level, plus the running stats.
namespace orbs {
    struct Choice {
        char const* name;
        float value = 0.f;
        ccColor3B color = { 255, 255, 255 };
    };

    enum class Option { Color, Size, Speed, Sound, Jackpot, Milestones };
    constexpr size_t OPTION_COUNT = 6;

    struct OptionInfo {
        char const* key;
        char const* title;
        std::vector<Choice> choices;
        int fallback;
    };

    inline OptionInfo const& info(Option option) {
        static std::array<OptionInfo, OPTION_COUNT> const all {{
            { "style/color", "Orb Color", {
                { "Classic", 0.f, { 150, 255, 255 } },
                { "Pink", 0.f, { 255, 110, 200 } },
                { "Red", 0.f, { 255, 70, 70 } },
                { "Orange", 0.f, { 255, 150, 40 } },
                { "Gold", 0.f, { 255, 220, 60 } },
                { "Green", 0.f, { 90, 255, 90 } },
                { "Purple", 0.f, { 180, 100, 255 } },
                { "White", 0.f, { 255, 255, 255 } },
                { "Rainbow", 0.f, { 255, 170, 255 } },
            }, 0 },
            { "style/size", "Orb Size", { { "Tiny", .6f }, { "Normal", 1.f }, { "Big", 1.5f }, { "Giant", 2.2f } }, 1 },
            { "style/speed", "Speed", { { "Slow", 1.6f }, { "Normal", 1.f }, { "Fast", .6f } }, 1 },
            { "style/sound", "Extra Sound", { { "None" }, { "Gold" }, { "Key" }, { "Chest" }, { "Crystal" }, { "Achievement" } }, 0 },
            // The value is "one in this many".
            { "style/jackpot", "x10 Jackpots", { { "Off", 0.f }, { "Rare", 10.f }, { "Often", 3.f }, { "Always", 1.f } }, 0 },
            // The value is the number of percent between bursts.
            { "style/milestones", "Mid-Level Orbs", { { "Off", 0.f }, { "Every 25%", 25.f }, { "Every 10%", 10.f } }, 0 },
        }};
        return all[static_cast<size_t>(option)];
    }

    // Kept in memory, because the milestone check reads it on every frame.
    inline std::array<int, OPTION_COUNT>& picks() {
        static auto loaded = [] {
            std::array<int, OPTION_COUNT> result {};
            auto const& saved = Mod::get()->getSaveContainerConst();
            for (size_t i = 0; i < OPTION_COUNT; ++i) {
                auto const& option = info(static_cast<Option>(i));
                int pick = option.fallback;
                if (auto value = saved.get(option.key)) {
                    pick = static_cast<int>(value.unwrap().asInt().unwrapOr(option.fallback));
                }
                result[i] = std::clamp(pick, 0, static_cast<int>(option.choices.size()) - 1);
            }
            return result;
        }();
        return loaded;
    }

    inline int pick(Option option) {
        return picks()[static_cast<size_t>(option)];
    }

    inline Choice const& chosen(Option option) {
        return info(option).choices[pick(option)];
    }

    inline void setPick(Option option, int value) {
        int const count = static_cast<int>(info(option).choices.size());
        value = ((value % count) + count) % count;
        picks()[static_cast<size_t>(option)] = value;
        save(info(option).key, value);
    }

    // Part of the orb picture to use for the orb with this number.
    inline int orbCell(int index) {
        int const color = pick(Option::Color);
        return color == art::RAINBOW_CELL ? art::RAINBOW_ORDER[index % art::RAINBOW_ORDER.size()] : color;
    }

    inline ccColor3B cellColor(int cell) {
        return info(Option::Color).choices[cell].color;
    }

    inline char const* extraSound() {
        switch (pick(Option::Sound)) {
            case 1: return "gold02.ogg";
            case 2: return "secretKey.ogg";
            case 3: return "chestOpen01.ogg";
            case 4: return "crystal01.ogg";
            case 5: return "achievement_01.ogg";
            default: return nullptr;
        }
    }

    // ---- Jackpots ----
    constexpr int JACKPOT_MULTIPLIER = 10;

    inline int rollMultiplier() {
        int const oneIn = static_cast<int>(chosen(Option::Jackpot).value);
        return oneIn > 0 && std::rand() % oneIn == 0 ? JACKPOT_MULTIPLIER : 1;
    }

    inline int multiplied(int amount, int multiplier) {
        return static_cast<int>(std::min<int64_t>(static_cast<int64_t>(amount) * multiplier, MAX_AMOUNT));
    }

    // ---- Stats ----
    enum class Stat { Orbs, Stars, Completions, NewBests, Jackpots, Biggest };

    inline char const* statKey(Stat stat) {
        switch (stat) {
            case Stat::Orbs: return "stats/orbs";
            case Stat::Stars: return "stats/stars";
            case Stat::Completions: return "stats/completions";
            case Stat::NewBests: return "stats/new-bests";
            case Stat::Jackpots: return "stats/jackpots";
            default: return "stats/biggest";
        }
    }

    inline int64_t getStat(Stat stat) {
        auto value = Mod::get()->getSaveContainerConst().get(statKey(stat));
        return value ? value.unwrap().asInt().unwrapOr(0) : 0;
    }

    inline void addStat(Stat stat, int64_t amount) {
        if (amount > 0) save(statKey(stat), getStat(stat) + amount);
    }

    inline void recordOrbs(int64_t amount) {
        addStat(Stat::Orbs, amount);
        if (amount > getStat(Stat::Biggest)) save(statKey(Stat::Biggest), amount);
    }

    struct Rank {
        char const* name;
        int64_t from;
    };

    constexpr std::array RANKS {
        Rank { "Orb Rookie", 0 }, Rank { "Orb Collector", 1'000 }, Rank { "Orb Hoarder", 10'000 },
        Rank { "Orb Tycoon", 100'000 }, Rank { "Orb Legend", 1'000'000 }, Rank { "Orb God", 100'000'000 },
    };

    inline size_t rankFor(int64_t orbs) {
        size_t best = 0;
        for (size_t i = 0; i < RANKS.size(); ++i) {
            if (orbs >= RANKS[i].from) best = i;
        }
        return best;
    }

    // True while the menu creates a preview, so it gets the style as well.
    inline bool s_previewing = false;

    // The style is only used in levels and previews. Chests, quests and shops keep the normal look.
    inline bool styleApplies() {
        return s_previewing || PlayLayer::get();
    }
}
