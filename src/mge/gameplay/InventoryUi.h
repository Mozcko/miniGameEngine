#pragma once

#include <mge/core/ecs/Registry.h>
#include <mge/gameplay/Inventory.h>
#include <mge/ui/Ui.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// Inventory slots on screen (#515), on the drag & drop of the UI toolkit: with the mouse, or confirm to pick
// up and confirm to put. Only this header needs mge_ui: link it (`MODULES … ui gameplay`).
//
//   ui::InventoryUi m_bagUi;
//   m_ui.beginPanel("bag", …);
//   const auto shown = m_bagUi.slots(m_ui, items, registry, hero, 0, 20);
//   m_bagUi.slots(m_ui, items, registry, chest, 0, 10); // Drags go between them
//   m_ui.endPanel();
//   m_bagUi.drawDragged(m_ui, items, registry);         // Over everything else
//   if (shown.pointed >= 0 && useKey) items.useItem(registry, magic, hero, shown.pointed);
namespace mge::ui {

    class InventoryUi {
    public:
        struct Options {
            int columns = 8;
            float cell = 48.0f;   // Pixels
            bool half = false;    // Drops half of a stack: while Shift is down, for instance
            bool tooltips = true; // Title and description
        };
        struct Result {
            int pointed = -1; // The slot under the mouse, or with the focus, also if it's empty
            int moved = 0;    // How many items were dropped here now
        };
        // How an item looks. By default, the first letters of its title, and how many there are
        using DrawItem = std::function<void(Context&, const Rect&, const InventorySlot&, const ItemDef*)>;
        DrawItem drawItem = &InventoryUi::drawLetters;

        // `count` slots of `owner`, from `first` on, in rows
        Result slots(Context& ui, ItemSystem& items, Registry& registry, Entity owner, int first, int count,
                     const Options& options);
        Result slots(Context& ui, ItemSystem& items, Registry& registry, Entity owner, int first, int count) {
            return slots(ui, items, registry, owner, first, count, Options());
        }
        // What the mouse carries. After everything else
        void drawDragged(Context& ui, const ItemSystem& items, Registry& registry);

        static void drawLetters(Context& ui, const Rect& rect, const InventorySlot& slot, const ItemDef* def);

    private:
        static constexpr const char* kDragType = "mge.inventory";
        static constexpr int kMostSlots = 1 << 16; // Of an inventory: a dragged slot is one number for the UI

        struct Place {
            Entity owner{};
            int slot = -1;
        };
        int numberOf(Registry& registry, Entity owner);
        Place placeOf(int number) const;
        const InventorySlot* find(Registry& registry, const Place& place) const;

        std::vector<Entity> m_owners; // That were shown
        float m_cell = 48.0f;
    };

    inline int InventoryUi::numberOf(Registry& registry, Entity owner) {
        auto place = std::find(m_owners.begin(), m_owners.end(), owner);
        if (place == m_owners.end()) {
            place = std::find_if(m_owners.begin(), m_owners.end(),
                                 [&registry](Entity other) { return !registry.valid(other); });
            place = place == m_owners.end() ? m_owners.insert(place, owner) : place;
            *place = owner;
        }
        return static_cast<int>(place - m_owners.begin()) * kMostSlots;
    }

    inline InventoryUi::Place InventoryUi::placeOf(int number) const {
        const auto owner = static_cast<std::size_t>(std::max(number, 0) / kMostSlots);
        return owner < m_owners.size() ? Place{m_owners[owner], std::max(number, 0) % kMostSlots} : Place{};
    }

    inline const InventorySlot* InventoryUi::find(Registry& registry, const Place& place) const {
        const Inventory* inventory =
            registry.valid(place.owner) ? registry.tryGet<Inventory>(place.owner) : nullptr;
        return inventory && place.slot >= 0 && place.slot < static_cast<int>(inventory->slots.size())
                   ? &inventory->slots[static_cast<std::size_t>(place.slot)]
                   : nullptr;
    }

    inline InventoryUi::Result InventoryUi::slots(Context& ui, ItemSystem& items, Registry& registry,
                                                  Entity owner, int first, int count,
                                                  const Options& options) {
        Result result;
        const int number = numberOf(registry, owner);
        m_cell = options.cell;
        const std::string id = "inventory" + std::to_string(owner.index) + ":" + std::to_string(first);
        ui.beginGrid(id, std::max(options.columns, 1), glm::vec2(options.cell));
        for (int i = first; i < first + count; ++i) {
            const InventorySlot* slot = find(registry, {owner, i});
            if (!slot) {
                break;
            }
            ui.imageButton("slot" + std::to_string(i), nullptr,
                           glm::vec2(options.cell - 2.0f * ui.style().framePadding));
            const Rect rect = ui.lastRect();
            if (ui.lastHovered() || ui.lastFocused()) {
                result.pointed = i;
            }
            const ItemDef* def = slot->empty() ? nullptr : items.library().item(slot->item);
            if (!slot->empty()) {
                drawItem(ui, rect, *slot, def);
                ui.dragSource(kDragType, number + i);
                if (options.tooltips && def) {
                    ui.tooltip(def->description.empty() ? def->title : def->title + ": " + def->description);
                }
            } else if (!slot->name.empty()) {
                const float scale = 0.5f * ui.textScale();
                ui.drawText(rect.pos + glm::vec2(4.0f * scale), slot->name, ui.style().textMuted, scale);
            }
            if (!ui.isDragging(kDragType)) {
                continue;
            }
            const InventorySlot* dragged = find(registry, placeOf(ui.dragValue()));
            if (dragged && !items.accepts(*slot, dragged->item)) {
                ui.drawRect(rect, {0.0f, 0.0f, 0.0f, 0.5f}); // Not here
            }
            int from = -1;
            if (ui.dropTarget(kDragType, from) && dragged) {
                const Place source = placeOf(from);
                const int all = dragged->count;
                result.moved += items.move(registry, source.owner, source.slot, owner, i,
                                           options.half ? (all + 1) / 2 : all);
            }
        }
        ui.endGrid();
        return result;
    }

    inline void InventoryUi::drawDragged(Context& ui, const ItemSystem& items, Registry& registry) {
        const InventorySlot* slot =
            ui.isDragging(kDragType) ? find(registry, placeOf(ui.dragValue())) : nullptr;
        if (slot && !slot->empty()) {
            const glm::vec2 size(0.8f * m_cell * ui.scale());
            const Rect rect{ui.input().mouse - 0.5f * size, size};
            ui.drawRect(rect, ui.style().frameHovered);
            drawItem(ui, rect, *slot, items.library().item(slot->item));
        }
    }

    inline void InventoryUi::drawLetters(Context& ui, const Rect& rect, const InventorySlot& slot,
                                         const ItemDef* def) {
        const float scale = 0.5f * ui.textScale();
        const float glyph = 8.0f * scale;
        const std::string& title = def ? def->title : slot.item;
        const auto letters = static_cast<std::size_t>(std::max((rect.size.x - glyph) / glyph, 1.0f));
        ui.drawText(rect.pos + glm::vec2(0.5f * glyph), title.substr(0, letters), ui.style().text, scale);
        if (slot.count > 1) {
            const std::string count = std::to_string(slot.count);
            const float width = 2.0f * glyph * static_cast<float>(count.size());
            ui.drawText(rect.max() - glm::vec2(width + 0.5f * glyph, 2.5f * glyph), count, ui.style().accent,
                        2.0f * scale);
        }
    }

} // namespace mge::ui
