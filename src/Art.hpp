#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>

using namespace geode::prelude;

// The mod's own pictures. The orbs are already drawn in every color, so coloring an orb only
// means showing another part of the picture. No custom shaders, nothing special for the
// graphics card.
namespace art {
    // Cells of orbs.png, three per row, in the same order as the "Orb Color" choices.
    constexpr int RAINBOW_CELL = 8;
    constexpr std::array RAINBOW_ORDER { 2, 3, 4, 5, 0, 6, 1 };
    // The orb fills this much of its cell.
    constexpr float ORB_IN_CELL = .875f;

    // Null if the file is missing, for example because of a broken install.
    inline CCTexture2D* texture(char const* name) {
        return CCTextureCache::sharedTextureCache()->addImage(name, false);
    }

    inline CCTexture2D* orbs() {
        return texture("orbs.png"_spr);
    }

    inline void showCell(CCSprite* sprite, CCTexture2D* sheet, int cell) {
        auto const size = sheet->getContentSize() / 3.f;
        CCRect const rect { size.width * (cell % 3), size.height * (cell / 3), size.width, size.height };
        if (sprite->getTexture() != sheet) sprite->setTexture(sheet);
        sprite->setTextureRect(rect);
    }

    // The light inside and around a flying orb, added on top of it like the game does with its
    // own orbs. bloom.png has the same cells as orbs.png, on black, and adding black does nothing.
    inline void setBloom(CCSprite* orb, int cell) {
        auto sheet = texture("bloom.png"_spr);
        if (!sheet) return;
        auto bloom = static_cast<CCSprite*>(orb->getChildByID("bloom"_spr));
        if (!bloom) {
            bloom = CCSprite::create();
            bloom->setID("bloom"_spr);
            orb->addChild(bloom, 1);
        }
        showCell(bloom, sheet, cell);
        // After setting the picture, because that also resets the blending.
        bloom->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        auto const size = orb->getContentSize();
        bloom->setPosition({ size.width / 2, size.height / 2 });
        // The orb's edge is at this part of the light's cell.
        constexpr float EDGE = .4f;
        bloom->setScale(size.width * ORB_IN_CELL / (std::max(bloom->getContentSize().width, 1.f) * EDGE));
    }

    // Swaps the picture of an existing orb and keeps its size on screen.
    inline void recolor(CCSprite* sprite, CCTexture2D* sheet, int cell) {
        float const before = sprite->getContentSize().width;
        showCell(sprite, sheet, cell);
        float const after = sprite->getContentSize().width * ORB_IN_CELL;
        if (before > 0.f && after > 0.f) sprite->setScale(sprite->getScale() * before / after);
    }

    // These never return null, so a missing picture can't crash the menu.
    inline CCSprite* sprite(char const* name) {
        auto image = texture(name);
        auto result = image ? CCSprite::createWithTexture(image) : nullptr;
        return result ? result : CCSprite::create();
    }

    inline CCSprite* orb(int cell, float diameter) {
        auto result = CCSprite::create();
        if (auto sheet = orbs()) {
            showCell(result, sheet, cell);
            result->setScale(diameter / (result->getContentSize().width * ORB_IN_CELL));
        }
        return result;
    }

    // Shows another color on an orb made by flyingOrb.
    inline void setFlying(CCSprite* orb, int cell) {
        if (auto sheet = texture("flying.png"_spr)) {
            showCell(orb, sheet, cell);
            setBloom(orb, cell);
        }
    }

    // A small glowing orb, the same as the ones that fly in a level.
    inline CCSprite* flyingOrb(int cell, float diameter) {
        auto result = CCSprite::create();
        setFlying(result, cell);
        result->setScale(diameter / (std::max(result->getContentSize().width, 1.f) * ORB_IN_CELL));
        return result;
    }

    inline NineSlice* sliced(char const* name, CCSize size) {
        auto result = NineSlice::create(texture(name) ? name : "square02b_001.png");
        result->setContentSize(size);
        return result;
    }
}
