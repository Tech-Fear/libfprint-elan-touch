/* Per-sensor ELAN correction maps. Reference: elantouch/calibrate.py, LGPL-2.1-or-later. */
#include "bands.hpp"
#include <opencv2/imgproc.hpp>
#include <cstdint>
#include <vector>

namespace elan_touch {
struct CalibrationMaps { Image gain, ridge, detail; };

CalibrationMaps build_maps(const std::vector<Image> &raw_touches) {
  if(raw_touches.size()<2)throw std::invalid_argument("at least two touches required");
  Image mean=Image::zeros(side,side);
  for(const auto &touch:raw_touches) {
    if(touch.rows!=side || touch.cols!=side)throw std::invalid_argument("80x80 touch required");
    mean+=touch;
  }
  mean/=static_cast<float>(raw_touches.size());
  Image smooth,gain;
  cv::GaussianBlur(mean,smooth,cv::Size(),10.0,10.0,cv::BORDER_DEFAULT);
  double min_smooth,max_smooth;
  cv::minMaxLoc(smooth,&min_smooth,&max_smooth);
  if(min_smooth<=0 || !std::isfinite(max_smooth))throw std::invalid_argument("empty calibration touches");
  cv::divide(mean,smooth,gain);
  double min_gain,max_gain;
  cv::minMaxLoc(gain,&min_gain,&max_gain);
  if(min_gain<=0 || !std::isfinite(max_gain))throw std::invalid_argument("invalid sensor gain");
  Image ridge=Image::zeros(side,side),detail=Image::zeros(side,side);
  for(const auto &touch:raw_touches) {
    Image corrected;
    cv::divide(touch,gain,corrected);
    ridge+=ridge_band(corrected);
    detail+=detail_band(corrected);
  }
  ridge/=static_cast<float>(raw_touches.size());
  detail/=static_cast<float>(raw_touches.size());
  ridge-=static_cast<float>(cv::mean(ridge)[0]);
  detail-=static_cast<float>(cv::mean(detail)[0]);
  return {gain,ridge,detail};
}
}

#ifndef ELAN_TOUCH_NO_CALIBRATION_STANDALONE
int main() {
  std::uint32_t count=0;
  if(std::fread(&count,sizeof(count),1,stdin)!=1 || count<2 || count>256)return 2;
  std::vector<elan_touch::Image> touches;
  for(std::uint32_t i=0;i<count;++i) {
    elan_touch::Image image(80,80);
    if(std::fread(image.ptr<float>(),sizeof(float),image.total(),stdin)!=image.total())return 2;
    touches.push_back(image);
  }
  const auto maps=elan_touch::build_maps(touches);
  for(const auto &image:{maps.gain,maps.ridge,maps.detail})
    if(std::fwrite(image.ptr<float>(),sizeof(float),image.total(),stdout)!=image.total())return 3;
  return 0;
}
#endif
