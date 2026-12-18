/* ELAN settled-touch accumulator. Reference: elantouch/engine.py. LGPL-2.1-or-later. */
#include "condition.h"
#include "bands.hpp"
#include <cmath>
#include <cstring>
#include <new>
#include <vector>

struct ElanTouchCondition {
  elan_touch::Image background, gain, previous;
  std::vector<elan_touch::Image> run;
  bool done=false;
};

static float
correlation(const elan_touch::Image &a, const elan_touch::Image &b) {
  const elan_touch::Image ac=a-static_cast<float>(cv::mean(a)[0]);
  const elan_touch::Image bc=b-static_cast<float>(cv::mean(b)[0]);
  return ac.dot(bc)/std::sqrt(ac.dot(ac)*bc.dot(bc)+1e-9f);
}

extern "C" ElanTouchCondition *
elan_touch_condition_new(const float *background, const float *gain) {
  if(!background || !gain)return nullptr;
  for(int i=0;i<elan_touch::side*elan_touch::side;++i)
    if(!std::isfinite(background[i]) || !std::isfinite(gain[i]) || gain[i]<=0)return nullptr;
  try {
    auto *state=new ElanTouchCondition;
    state->background=elan_touch::Image(80,80,const_cast<float *>(background)).clone();
    state->gain=elan_touch::Image(80,80,const_cast<float *>(gain)).clone();
    return state;
  } catch (...) {return nullptr;}
}

extern "C" int
elan_touch_condition_add(ElanTouchCondition *state, const uint16_t *frame) {
  if(!state || !frame)return -1;
  if(state->done)return 1;
  try {
    elan_touch::Image raw(80,80);
    for(int i=0;i<80*80;++i)raw(i/80,i%80)=static_cast<float>(frame[i]);
    elan_touch::Image image;
    cv::divide(raw-state->background,state->gain,image);
    elan_touch::Image ridge=elan_touch::ridge_band(image);
    if(!state->previous.empty() && correlation(state->previous,ridge)>=0.97f) {
      state->run.push_back(image);
      if(state->run.size()>=5)state->done=true;
    } else if(state->run.size()<3) {
      state->run.clear();
      state->run.push_back(image);
    } else {
      state->done=true;
    }
    state->previous=std::move(ridge);
    return state->done ? 1:0;
  } catch (...) {return -1;}
}

extern "C" int
elan_touch_condition_finish(ElanTouchCondition *state, float *image) {
  if(!state || !image || state->run.size()<3)return -1;
  try {
    elan_touch::Image mean=elan_touch::Image::zeros(80,80);
    for(const auto &item:state->run)mean+=item;
    mean/=static_cast<float>(state->run.size());
    std::memcpy(image,mean.ptr<float>(),80*80*sizeof(float));
    return 0;
  } catch (...) {return -1;}
}

extern "C" void
elan_touch_condition_free(ElanTouchCondition *state) {
  delete state;
}

extern "C" int
elan_touch_same_placement(const float *first, const float *second) {
  if(!first || !second)return -1;
  try {
    const auto a=elan_touch::ridge_band(elan_touch::Image(80,80,const_cast<float *>(first)));
    const auto b=elan_touch::ridge_band(elan_touch::Image(80,80,const_cast<float *>(second)));
    return correlation(a,b)>=0.90f ? 1:0;
  } catch (...) {return -1;}
}
