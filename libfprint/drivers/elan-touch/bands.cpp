/* Experimental 80x80 band extraction for ELAN 04f3:0c4f.
 * Reference implementation: mmhanda/elan-touch, LGPL-2.1-or-later.
 * This is an offline numerical prototype. No driver path calls it yet.
 */
#include "bands.hpp"
#include <opencv2/imgproc.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace elan_touch {
Image local_normalize(const Image &src) {
  Image squared, scale, out;
  cv::multiply(src, src, squared);
  cv::GaussianBlur(squared, scale, cv::Size(), 8.0, 8.0, cv::BORDER_DEFAULT);
  cv::sqrt(scale, scale);
  scale += 0.001f;
  cv::divide(src, scale, out);
  return out;
}

Image remove_fixed_pattern(const Image &band, const Image &pattern) {
  if (band.size() != pattern.size()) throw std::invalid_argument("fixed pattern size mismatch");
  Image centered = band - static_cast<float>(cv::mean(band)[0]);
  const double denominator = pattern.dot(pattern) + 1e-9;
  const float factor = static_cast<float>(centered.dot(pattern) / denominator);
  return local_normalize(centered - factor * pattern);
}

Image ridge_band(const Image &src) {
  Image low, high;
  cv::GaussianBlur(src, low, cv::Size(), 1.0, 1.0, cv::BORDER_DEFAULT);
  cv::GaussianBlur(src, high, cv::Size(), 4.5, 4.5, cv::BORDER_DEFAULT);
  return local_normalize(low - high);
}

Image detail_band(const Image &src) {
  if (src.rows != side || src.cols != side) throw std::invalid_argument("80x80 image required");
  Image window(side, side), weighted;
  for (int y = 0; y < side; ++y) {
    const float wy = std::pow(0.5f - 0.5f * std::cos(2.0 * CV_PI * y / (side - 1)), 0.25f);
    for (int x = 0; x < side; ++x) {
      const float wx = std::pow(0.5f - 0.5f * std::cos(2.0 * CV_PI * x / (side - 1)), 0.25f);
      window(y, x) = wy * wx;
    }
  }
  cv::multiply(src, window, weighted);
  cv::Mat complex;
  cv::dft(weighted, complex, cv::DFT_COMPLEX_OUTPUT);
  for (int y = 0; y < side; ++y) {
    const float fy = static_cast<float>(std::min(y, side - y)) / side;
    for (int x = 0; x < side; ++x) {
      const float fx = static_cast<float>(std::min(x, side - x)) / side;
      const float frequency = std::hypot(fx, fy);
      const float lo = 1.0f / 4.6f, hi = 1.0f / 2.4f;
      const float pass = 1.0f / (1.0f + std::exp(-(frequency - lo) / 0.008f)) /
                         (1.0f + std::exp((frequency - hi) / 0.008f));
      complex.at<cv::Vec2f>(y, x) *= pass;
    }
  }
  Image filtered;
  cv::dft(complex, filtered, cv::DFT_INVERSE | cv::DFT_REAL_OUTPUT | cv::DFT_SCALE);
  return local_normalize(filtered);
}
}  // namespace elan_touch

#ifndef ELAN_TOUCH_NO_STANDALONE
int main() {
  elan_touch::Image src(elan_touch::side, elan_touch::side);
  if (std::fread(src.ptr<float>(), sizeof(float), src.total(), stdin) != src.total()) return 2;
  auto ridge = elan_touch::ridge_band(src);
  auto detail = elan_touch::detail_band(src);
  elan_touch::Image ridge_pattern(elan_touch::side, elan_touch::side);
  const auto received = std::fread(ridge_pattern.ptr<float>(), sizeof(float), ridge_pattern.total(), stdin);
  if (received != 0) {
    if (received != ridge_pattern.total()) return 2;
    elan_touch::Image detail_pattern(elan_touch::side, elan_touch::side);
    if (std::fread(detail_pattern.ptr<float>(), sizeof(float), detail_pattern.total(), stdin)
        != detail_pattern.total()) return 2;
    ridge = elan_touch::remove_fixed_pattern(ridge, ridge_pattern);
    detail = elan_touch::remove_fixed_pattern(detail, detail_pattern);
  }
  if (std::fwrite(ridge.ptr<float>(), sizeof(float), ridge.total(), stdout) != ridge.total()) return 3;
  if (std::fwrite(detail.ptr<float>(), sizeof(float), detail.total(), stdout) != detail.total()) return 3;
  return 0;
}

#endif
