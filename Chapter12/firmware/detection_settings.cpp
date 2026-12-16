#include "detection_settings.h"

#include "detector_params.h"

DetectionSettings factorySettings() {
  DetectionSettings s;
  s.aeThreshold = DetectorParams::AE_THRESHOLD;
  s.tMin = DetectorParams::T_MEAN_MIN;
  s.tMax = DetectorParams::T_MEAN_MAX;
  s.rhMin = DetectorParams::RH_MEAN_MIN;
  s.rhMax = DetectorParams::RH_MEAN_MAX;
  return s;
}

DetectionSettings clampToEnvelope(DetectionSettings s) {
  using namespace SafetyEnvelope;
  if (s.tMin < T_MIN) s.tMin = T_MIN;
  if (s.tMax > T_MAX) s.tMax = T_MAX;
  if (s.rhMin < RH_MIN) s.rhMin = RH_MIN;
  if (s.rhMax > RH_MAX) s.rhMax = RH_MAX;
  return s;
}
