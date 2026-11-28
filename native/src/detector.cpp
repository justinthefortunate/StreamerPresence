#include "detector.hpp"
#include "core.hpp"
#include <opencv2/imgproc.hpp>
#include <opencv2/core/ocl.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
namespace sp {
Detector::Detector(const std::string& model) {
    cv::setNumThreads(1); cv::ocl::setUseOpenCL(false);
    std::ifstream file(std::filesystem::u8path(model),std::ios::binary);
    if(!file)throw Fault("NanoDet model file not found");
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    net_=cv::dnn::readNetFromONNX(bytes);
    if(net_.empty()) throw Fault("could not load NanoDet");
    net_.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
    net_.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
}
float Detector::score(const cv::Mat& bgr) {
    if(bgr.empty()||bgr.type()!=CV_8UC3) throw Fault("expected nonempty BGR frame");
    const double scale=416.0/std::max(bgr.rows,bgr.cols);
    // Match Python's round-to-nearest-even, not C++ round-away-from-zero.
    const int w=std::clamp(static_cast<int>(std::nearbyint(bgr.cols*scale)),1,416);
    const int h=std::clamp(static_cast<int>(std::nearbyint(bgr.rows*scale)),1,416);
    cv::Mat image=cv::Mat::zeros(416,416,CV_8UC3);
    cv::Mat roi=image(cv::Rect((416-w)/2,(416-h)/2,w,h));
    cv::resize(bgr,roi,cv::Size(w,h),0,0,cv::INTER_AREA);
    cv::Mat f; image.convertTo(f,CV_32FC3);
    std::vector<cv::Mat> channels; cv::split(f,channels);
    const float mean[]={103.53f,116.28f,123.675f}, stddev[]={57.375f,57.12f,58.395f};
    for(int c=0;c<3;++c){for(int y=0;y<416;++y){auto* row=channels[c].ptr<float>(y);for(int x=0;x<416;++x) row[x]=(row[x]-mean[c])/stddev[c];}}
    cv::merge(channels,f);
    net_.setInput(cv::dnn::blobFromImage(f));
    std::vector<cv::Mat> out; net_.forward(out,net_.getUnconnectedOutLayersNames());
    std::vector<int> sizes; float best=0.f; int best_count=0,best_index=0;box_={};
    for(const auto& tensor:out){
        if(tensor.dims!=3||tensor.size[2]!=80) continue;
        if(tensor.size[0]!=1||tensor.type()!=CV_32F) throw Fault("unexpected NanoDet score tensor");
        sizes.push_back(tensor.size[1]);
        for(int i=0;i<tensor.size[1];++i){float p=tensor.ptr<float>(0,i)[0];if(!std::isfinite(p)||p<0.f||p>1.f)throw Fault("invalid score");if(p>best){best=p;best_count=tensor.size[1];best_index=i;}}
    }
    std::sort(sizes.begin(),sizes.end());
    if(sizes!=std::vector<int>{169,676,2704}) throw Fault("unexpected NanoDet output shapes");
    if(best_count){
        for(const auto& tensor:out){
            if(tensor.dims==3&&tensor.size[0]==1&&tensor.size[1]==best_count&&tensor.size[2]==32&&tensor.type()==CV_32F){
                int stride=best_count==2704?8:best_count==676?16:32;
                box_=decode_person(tensor.ptr<float>(0,best_index),best_index,stride,w,h,bgr.cols,bgr.rows);break;
            }
        }
    }
    return best;
}
}
