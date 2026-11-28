#pragma once
#include <string>
#include <string_view>
namespace sp {
enum class StatusTone { normal, brb, manual, idle, warning };
struct StatusPresentation {std::string heading,detail;StatusTone tone;};
inline StatusPresentation present_status(std::string_view msg){
 auto starts=[&](std::string_view p){return msg.starts_with(p);};
 auto has=[&](std::string_view p){return msg.find(p)!=std::string_view::npos;};
 if(msg=="Active - normal stream")return {"Monitoring","Automatic presence control is active.",StatusTone::normal};
 if(starts("Active - BRB"))return {"Automatic BRB","Microphone muted. Waiting for return.",StatusTone::brb};
 if(starts("Manual BRB"))return {"Manual control","BRB selected manually. Monitoring only.",StatusTone::manual};
 if(starts("Manual override"))return {"Manual control",std::string(msg),StatusTone::manual};
 if(has("Excluded scene"))return {"Excluded scene",std::string(msg),StatusTone::manual};
 if(has("Microphone unavailable")||has("Selected microphone is not available"))return {"Microphone unavailable",std::string(msg),StatusTone::manual};
 if(msg=="Paused"||msg=="Pausing")return {"Paused","Automatic scene and microphone control suspended.",StatusTone::idle};
 if(starts("Paused:")||starts("Check scene and microphone"))return {"Attention required",std::string(msg),StatusTone::warning};
 if(starts("Open Streamlabs")||starts("Waiting to reconnect"))return {"Waiting for Streamlabs",std::string(msg),StatusTone::idle};
 if(starts("Looking for Streamlabs")||starts("Connecting to Streamlabs")||msg=="Waiting for Streamlabs")return {"Connecting","Waiting for Streamlabs Desktop.",StatusTone::idle};
 if(starts("Streamlabs connected"))return {"Setup required","Select your sources and prepare the webcam.",StatusTone::idle};
 if(starts("Check the virtual camera preview"))return {"Confirm setup","Check the webcam preview, then enable automation.",StatusTone::idle};
 if(starts("Preparing Streamlabs"))return {"Preparing webcam","Connecting to the selected virtual webcam.",StatusTone::idle};
 if(starts("Waiting for confirmed presence"))return {"Waiting for presence","Automation will start when presence is confirmed.",StatusTone::idle};
 if(starts("Source change queued"))return {"Settings queued","Finishing the current automation transition before applying the source changes.",StatusTone::idle};
 if(starts("Resume automation to finish"))return {"Settings queued",std::string(msg),StatusTone::warning};
 if(msg=="Resuming automation")return {"Resuming","Restoring automatic monitoring.",StatusTone::idle};
 return {"Status",std::string(msg),StatusTone::idle};
}
enum class ConfirmChoice { proceed, cancel, dismiss };
struct ConfirmDecision {bool proceed,remember;};
inline ConfirmDecision confirm_decision(ConfirmChoice choice,bool update){
 if(choice==ConfirmChoice::dismiss)return {!update,true};
 return {choice==ConfirmChoice::proceed,false};
}
}
