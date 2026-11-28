#pragma once
#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include <string>
#include "advanced.hpp"
namespace sp {
class Detector {
    cv::dnn::Net net_;
    PersonBox box_;
public:
    explicit Detector(const std::string& model);
    float score(const cv::Mat& bgr);
    PersonBox box()const{return box_;}
};
}
