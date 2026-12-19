#pragma once
#include <array>
#include <cmath>
#include <algorithm>
#include <optional>

namespace osw {

    inline double smooth_temp(double prev_val, double new_val, double alpha = 0.25) {
        if (std::isnan(new_val) || new_val <= 0.0 || new_val > 300.0) {
            return (prev_val > 0.0) ? prev_val : 0.0;
        }
        if (prev_val <= 0.0) {
            return std::round(new_val * 10.0) / 10.0;
        }
        double v = prev_val * (1.0 - alpha) + new_val * alpha;
        return std::round(v * 10.0) / 10.0;
    }

    inline std::array<double, 3> build_imo(const std::array<double, 3>& prev_imo,
                                           const std::optional<std::array<double, 3>>& imo_opt,
                                           double fallback_temp,
                                           double alpha = 0.25) {
        if (imo_opt.has_value()) {
            const auto& raw = imo_opt.value();
            return {
                smooth_temp(prev_imo.at(0), raw.at(0), alpha),
                smooth_temp(prev_imo.at(1), raw.at(1), alpha),
                smooth_temp(prev_imo.at(2), raw.at(2), alpha)
            };
        }
        double t = std::round(fallback_temp * 10.0) / 10.0;
        return {t, t, t};
                                           }

                                           class TyreEmaFilter {
                                           public:
                                               int filter(size_t wheel_idx, double val_grezzo, double fallback_temp = 25.0, double alpha = 0.25) {
                                                   if (!(val_grezzo > 0.5 && val_grezzo < 180.0)) {
                                                       val_grezzo = fallback_temp;
                                                   }
                                                   double filtrato = val_grezzo;
                                                   if (has_prev_.at(wheel_idx) && std::abs(val_grezzo - prev_.at(wheel_idx)) <= 35.0) {
                                                       filtrato = (prev_.at(wheel_idx) * (1.0 - alpha)) + (val_grezzo * alpha);
                                                   }
                                                   prev_.at(wheel_idx) = filtrato;
                                                   has_prev_.at(wheel_idx) = true;
                                                   return std::clamp(static_cast<int>(std::round(filtrato)), 10, 150);
                                               }

                                           private:
                                               std::array<double, 4> prev_{0.0, 0.0, 0.0, 0.0};
                                               std::array<bool, 4> has_prev_{false, false, false, false};
                                           };

} // namespace osw
