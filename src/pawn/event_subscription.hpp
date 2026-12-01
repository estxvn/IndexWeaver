#pragma once

namespace omp_index::pawn {

template<class Pawn, class Handler>
[[nodiscard]] bool subscribeEvents(Pawn*& subscribed, Pawn& candidate, Handler& handler) noexcept {
    if (subscribed) {
        return subscribed == &candidate;
    }
    try {
        if (!candidate.getEventDispatcher().addEventHandler(&handler)) {
            return false;
        }
    } catch (...) {
        return false;
    }
    subscribed = &candidate;
    return true;
}

} // namespace omp_index::pawn
