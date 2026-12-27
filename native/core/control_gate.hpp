#pragma once
#include "bindings.hpp"
#include <cmath>

namespace sw {
// A disconnected pad returning zeros is not evidence that the operator released it.
class ControlGate {
    bool ready_ = false;
public:
    void reset() { ready_ = false; }
    bool ready() const { return ready_; }
    bool update(bool present, const InputState& input, const Profile& profile) {
        if (!present) reset();
        if (!present || ready_) return ready_;
        auto centered = [&](const AxisBinding& binding) {
            auto axis = input.axes.find(binding.axis);
            return axis != input.axes.end() && std::abs(axis->second) <= binding.deadzone;
        };
        ready_ = input.buttons.empty() && centered(profile.forward) && centered(profile.turn);
        return ready_;
    }
};
} // namespace sw
