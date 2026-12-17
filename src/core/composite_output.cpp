#include "core/composite_output.hpp"

namespace telemetry::core {

void CompositeOutput::add_output(device::IDeviceOutput& output) {
    outputs_.push_back(&output);
}

std::string_view CompositeOutput::device_name() const noexcept {
    return "CompositeMultiOutputRouter";
}

bool CompositeOutput::open() {
    bool any_opened = false;
    for (auto* out : outputs_) {
        if (out != nullptr && out->open()) {
            any_opened = true;
        }
    }
    return any_opened;
}

void CompositeOutput::close() noexcept {
    for (auto* out : outputs_) {
        if (out != nullptr) {
            out->close();
        }
    }
}

bool CompositeOutput::send(const TelemetryFrame& frame) {
    bool any_sent = false;
    for (auto* out : outputs_) {
        if (out != nullptr && out->send(frame)) {
            any_sent = true;
        }
    }
    return any_sent;
}

} // namespace telemetry::core
