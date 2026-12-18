/* ELAN 80x80 image bands. LGPL-2.1-or-later. */
#pragma once
#include <opencv2/core.hpp>

namespace elan_touch {
inline constexpr int side = 80;
using Image = cv::Mat1f;

Image local_normalize(const Image &src);
Image remove_fixed_pattern(const Image &band, const Image &pattern);
Image ridge_band(const Image &src);
Image detail_band(const Image &src);
}
