#pragma once

// Minimal float implementation of the trained classifier, used only by the
// host-side evaluation tool. The firmware runs the INT8 TensorFlow Lite model.
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

struct DenseLayer {
  int in = 0, out = 0;
  std::string activation;
  std::vector<float> weights;  // [in][out]
  std::vector<float> bias;
};

class FloatMlp {
 public:
  void load(const std::string &path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path);
    int features = 0;
    f >> features;
    mean_.resize(features);
    scale_.resize(features);
    for (auto &v : mean_) f >> v;
    for (auto &v : scale_) f >> v;
    int layers = 0;
    f >> layers;
    layers_.resize(layers);
    for (auto &l : layers_) {
      f >> l.in >> l.out >> l.activation;
      l.weights.resize(static_cast<size_t>(l.in) * l.out);
      l.bias.resize(l.out);
      for (auto &w : l.weights) f >> w;
      for (auto &b : l.bias) f >> b;
    }
  }

  std::vector<float> predict(const float *features) const {
    std::vector<float> x(mean_.size());
    for (size_t i = 0; i < x.size(); ++i) x[i] = (features[i] - mean_[i]) / scale_[i];
    for (const auto &l : layers_) {
      std::vector<float> y(l.out);
      for (int o = 0; o < l.out; ++o) {
        float s = l.bias[o];
        for (int i = 0; i < l.in; ++i) s += x[i] * l.weights[static_cast<size_t>(i) * l.out + o];
        y[o] = s;
      }
      if (l.activation == "relu") {
        for (auto &v : y) v = v > 0.0f ? v : 0.0f;
      } else if (l.activation == "softmax") {
        float m = y[0];
        for (float v : y) m = v > m ? v : m;
        float sum = 0.0f;
        for (auto &v : y) { v = std::exp(v - m); sum += v; }
        for (auto &v : y) v /= sum;
      }
      x.swap(y);
    }
    return x;
  }

 private:
  std::vector<float> mean_, scale_;
  std::vector<DenseLayer> layers_;
};
