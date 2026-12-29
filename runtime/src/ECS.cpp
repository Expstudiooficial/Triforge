#include "engine/ECS.h"
#include <algorithm>

namespace engine {

Entity Registry::create() {
    Entity e = nextId_++;
    alive_[e] = true;
    aliveList_.push_back(e);
    return e;
}
void Registry::destroy(Entity e) {
    if (!alive(e)) return;
    for (auto& erase : erasers_) erase(*this, e);
    alive_.erase(e);
    aliveList_.erase(std::remove(aliveList_.begin(), aliveList_.end(), e), aliveList_.end());
}
bool Registry::alive(Entity e) const { return alive_.find(e) != alive_.end(); }

} // namespace engine
