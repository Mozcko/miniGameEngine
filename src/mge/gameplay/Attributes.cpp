#include <mge/gameplay/Attributes.h>

#include <mge/core/EventBus.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace mge {

    namespace {
        // Of a step: a modifier that has less time than this left is over. Without it, one for a second would
        // last 61 steps of a 60th now and then.
        constexpr float kLastBit = 0.1f;

        bool makesSense(const AttributeModifier& modifier) {
            return !modifier.attribute.empty() && std::isfinite(modifier.value) &&
                   std::isfinite(modifier.duration) && modifier.duration >= 0.0f;
        }
    } // namespace

    bool Attributes::define(Attribute attribute) {
        if (attribute.name.empty() || !std::isfinite(attribute.base) || std::isnan(attribute.min) ||
            std::isnan(attribute.max)) {
            MGE_LOG_WARN("Gameplay", "Attributes::define: \"", attribute.name,
                         "\" needs a name, and a base and limits that are numbers");
            return false;
        }
        const int index = find(attribute.name);
        if (index >= 0) {
            m_attributes[static_cast<std::size_t>(index)] = std::move(attribute);
        } else {
            m_attributes.push_back(std::move(attribute));
            m_values.emplace_back();
        }
        refresh();
        return true;
    }

    bool Attributes::remove(std::string_view name) {
        const int index = find(name);
        if (index < 0) {
            return false;
        }
        m_attributes.erase(m_attributes.begin() + index);
        m_values.erase(m_values.begin() + index);
        refresh();
        return true;
    }

    int Attributes::find(std::string_view name) const {
        for (std::size_t i = 0; i < m_attributes.size(); ++i) {
            if (m_attributes[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    float Attributes::value(std::string_view name, float missing) const {
        const int index = find(name);
        return index < 0 ? missing : value(index);
    }

    float Attributes::base(std::string_view name, float missing) const {
        const int index = find(name);
        return index < 0 ? missing : m_attributes[static_cast<std::size_t>(index)].base;
    }

    bool Attributes::setBase(std::string_view name, float base) {
        const int index = find(name);
        if (index < 0 || !std::isfinite(base)) {
            return false;
        }
        const auto place = static_cast<std::size_t>(index);
        m_attributes[place].base = limited(place, base, 0);
        refresh();
        return true;
    }

    float Attributes::change(std::string_view name, float by) {
        const int index = find(name);
        if (index < 0 || !std::isfinite(by)) {
            return 0.0f;
        }
        // A limit may have come down since the base was set
        const auto place = static_cast<std::size_t>(index);
        const float before = limited(place, m_attributes[place].base, 0);
        const float after = limited(place, before + by, 0);
        m_attributes[place].base = after;
        refresh();
        return after - before;
    }

    ModifierId Attributes::addModifier(AttributeModifier modifier) {
        if (!makesSense(modifier)) {
            MGE_LOG_WARN("Gameplay", "Attributes::addModifier: the one for \"", modifier.attribute,
                         "\" from \"", modifier.source,
                         "\" needs an attribute, and a value and a duration that are numbers");
            return kInvalidModifier;
        }
        modifier.id = ++m_lastModifier;
        modifier.remaining = modifier.duration;
        m_modifiers.push_back(std::move(modifier));
        refresh();
        return m_lastModifier;
    }

    bool Attributes::removeModifier(ModifierId id) {
        const auto found = std::find_if(m_modifiers.begin(), m_modifiers.end(),
                                        [id](const AttributeModifier& m) { return m.id == id; });
        if (found == m_modifiers.end()) {
            return false;
        }
        m_modifiers.erase(found);
        refresh();
        return true;
    }

    int Attributes::removeModifiers(std::string_view source) {
        const auto end = std::remove_if(m_modifiers.begin(), m_modifiers.end(),
                                        [source](const AttributeModifier& m) { return m.source == source; });
        const auto count = static_cast<int>(m_modifiers.end() - end);
        if (count > 0) {
            m_modifiers.erase(end, m_modifiers.end());
            refresh();
        }
        return count;
    }

    bool Attributes::updateModifier(ModifierId id, float value, float remaining) {
        for (AttributeModifier& modifier : m_modifiers) {
            if (modifier.id != id) {
                continue;
            }
            if (!std::isfinite(value) || !std::isfinite(remaining) || remaining < 0.0f) {
                return false;
            }
            modifier.value = value;
            modifier.remaining = remaining;
            // It may have become one that lasts, one that doesn't, or a longer one
            modifier.duration = remaining > 0.0f ? std::max(modifier.duration, remaining) : 0.0f;
            refresh();
            return true;
        }
        return false;
    }

    const AttributeModifier* Attributes::modifier(ModifierId id) const {
        for (const AttributeModifier& modifier : m_modifiers) {
            if (modifier.id == id) {
                return &modifier;
            }
        }
        return nullptr;
    }

    void Attributes::update(float dt) {
        if (dt <= 0.0f) {
            return;
        }
        const auto end = std::remove_if(m_modifiers.begin(), m_modifiers.end(), [dt](AttributeModifier& m) {
            if (m.duration <= 0.0f) {
                return false;
            }
            m.remaining -= dt;
            return m.remaining < dt * kLastBit;
        });
        if (end != m_modifiers.end()) {
            m_modifiers.erase(end, m_modifiers.end());
            refresh();
        }
    }

    void Attributes::restoreAttributes(std::vector<Attribute> attributes) {
        m_attributes.clear();
        m_values.clear();
        for (Attribute& attribute : attributes) {
            define(std::move(attribute));
        }
        refresh();
    }

    void Attributes::restoreModifiers(std::vector<AttributeModifier> modifiers) {
        m_modifiers.clear();
        for (const AttributeModifier& modifier : modifiers) {
            setLastModifier(modifier.id);
        }
        for (AttributeModifier& modifier : modifiers) {
            if (!makesSense(modifier)) {
                continue;
            }
            if (modifier.id == kInvalidModifier || this->modifier(modifier.id)) {
                modifier.id = ++m_lastModifier; // Written by hand
            }
            if (!(modifier.remaining > 0.0f) || modifier.duration == 0.0f) {
                modifier.remaining = modifier.duration;
            }
            m_modifiers.push_back(std::move(modifier));
        }
        // What was loaded is no change
        for (Value& value : m_values) {
            value.known = false;
        }
        refresh();
    }

    float Attributes::raw(std::size_t index) const {
        const Value& value = m_values[index];
        if (value.replaced) {
            return value.replacement;
        }
        const float result =
            (m_attributes[index].base + value.add) * std::max(1.0f + value.percent, 0.0f) * value.multiply;
        return std::isnan(result) ? 0.0f : result; // Infinity times 0
    }

    // `depth` = how many times it went on to the attribute that gives the limit. It can't be more often than
    // there are attributes, unless they go round in circles.
    float Attributes::limited(std::size_t index, float value, std::size_t depth) const {
        const Attribute& attribute = m_attributes[index];
        float highest = attribute.max;
        if (!attribute.maxFrom.empty() && depth < m_attributes.size()) {
            const int other = find(attribute.maxFrom);
            if (other >= 0) {
                const auto place = static_cast<std::size_t>(other);
                highest = std::min(highest, limited(place, raw(place), depth + 1));
            }
        }
        return std::max(std::min(value, highest), attribute.min);
    }

    void Attributes::refresh() {
        for (Value& value : m_values) {
            value.add = 0.0f;
            value.percent = 0.0f;
            value.multiply = 1.0f;
            value.replaced = false;
        }
        for (const AttributeModifier& modifier : m_modifiers) {
            const int index = find(modifier.attribute);
            if (index < 0) {
                continue;
            }
            Value& value = m_values[static_cast<std::size_t>(index)];
            switch (modifier.op) {
            case ModifierOp::Add: value.add += modifier.value; break;
            case ModifierOp::Percent: value.percent += modifier.value; break;
            case ModifierOp::Multiply: value.multiply *= modifier.value; break;
            case ModifierOp::Override:
                if (!value.replaced || modifier.priority >= value.priority) {
                    value.replaced = true;
                    value.replacement = modifier.value;
                    value.priority = modifier.priority;
                }
                break;
            }
        }
        for (std::size_t i = 0; i < m_attributes.size(); ++i) {
            m_values[i].now = limited(i, raw(i), 0);
        }
        m_unreported = true;
    }

    void updateAttributes(Registry& registry, EventBus* events, float dt) {
        registry.each<Attributes>([&](Entity entity, Attributes& attributes) {
            attributes.update(dt);
            attributes.reportChanges([&](const Attribute& attribute, float before, float after) {
                if (events) {
                    events->emit(AttributeChanged{entity, attribute.name, before, after});
                }
            });
        });
    }

    void addAttributeSystem(World& world, EventBus* events) {
        world.addSystem(SystemPhase::Fixed, "AttributeSystem",
                        [events](World& w, float dt) { updateAttributes(w.registry(), events, dt); });
    }

} // namespace mge
