#include "core.hpp"
#include "detector.hpp"
#include <opencv2/videoio.hpp>
#include <chrono>
#include <iomanip>
#include <iostream>
int main(int argc,char** argv){
    if(argc!=3){std::cerr<<"Usage: video_benchmark model.onnx video_file\n";return 2;}
    try {
        sp::Detector detector(argv[1]); cv::VideoCapture video(argv[2]);
        if(!video.isOpened())throw sp::Fault("could not open video");
        double fps=video.get(cv::CAP_PROP_FPS);if(!std::isfinite(fps)||fps<2)throw sp::Fault("invalid video frame rate");
        cv::Mat frame; sp::Presence timer(5,2); long long i=0; double next=0; int samples=0;
        std::cout<<"timestamp_s,person_score,processing_ms,transition\n"<<std::fixed<<std::setprecision(6);
        while(video.read(frame)){
            double t=i++/fps;if(t+1e-6<next)continue;next+=.5;
            auto start=std::chrono::steady_clock::now();float score=detector.score(frame);
            double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            auto state=timer.update(score>=.35,t);++samples;
            std::cout<<t<<','<<score<<','<<ms<<','<<(state?(*state?"PRESENT":"ABSENT"):"")<<'\n';
        }
        if(!samples)throw sp::Fault("no decoded frames");
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
