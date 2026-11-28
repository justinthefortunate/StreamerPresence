#pragma once
namespace sp {
enum class LaunchMode { setup, automatic, review };
inline LaunchMode launch_mode(bool approved_resume,bool complete,bool pending){
 if(pending)return LaunchMode::review;
 return approved_resume&&complete?LaunchMode::automatic:LaunchMode::setup;
}
}
