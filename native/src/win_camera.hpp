#pragma once
#include "session.hpp"
#include "device_selection.hpp"
#include "detector.hpp"
#include <opencv2/videoio.hpp>
#include <opencv2/imgproc.hpp>
#include <mutex>
#include <thread>
#include <vector>
namespace sp {

std::vector<Device> virtual_devices();
class CameraFeed final:public Feed {
 std::jthread worker_; std::mutex mutex_; std::optional<Evidence> latest_;std::uint64_t revision_=0;std::shared_ptr<LiveAdvanced> live_; std::string error_; bool hard_=false;
 double capture_started_=0.;
 std::function<void(const cv::Mat&,float)> preview_;
public:
 CameraFeed(const Settings&,const Device&,const std::string& model,std::function<void(const cv::Mat&,float)> preview);
 ~CameraFeed() override;
 Evidence current() override;
};
}
