#pragma once

namespace mge {

    class Reflection;

    // Attributes, for scenes and saves. In JSON:
    //   "Attributes": {
    //     "attributes": [{"name": "maxHealth", "base": 100},
    //                    {"name": "health", "base": 80, "min": 0, "maxFrom": "maxHealth"}],
    //     "modifiers": [{"attribute": "maxHealth", "op": "percent", "value": 0.2, "duration": 10,
    //                    "source": "potion"}]
    //   }
    // Fields that have their default value aren't written. `op` = add, percent, multiply or override.
    void registerGameplayComponents(Reflection& reflection);

} // namespace mge
