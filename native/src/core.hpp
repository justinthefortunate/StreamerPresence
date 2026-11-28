#pragma once
#include <cmath>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include "advanced.hpp"
namespace sp {
inline constexpr double camera_sample_interval=0.5; // 2 inference/preview updates per second
struct Fault : std::runtime_error { using std::runtime_error::runtime_error; };
struct Temporary : Fault { using Fault::Fault; };
struct CameraInterrupted : Temporary { using Temporary::Temporary; };
// A read-only race or unsupported scene is not an uncertain write.
struct ManualRead : Temporary { using Temporary::Temporary; };
struct MissingMic : ManualRead {
    std::string scene;
    explicit MissingMic(std::string id):ManualRead("Selected microphone is not available in this scene"),scene(std::move(id)){}
};
using Flag = std::optional<bool>;
struct Evidence { double time; Flag raw, confirmed; };
class Presence {
    double away_, back_, gap_; Flag state_, candidate_; std::optional<double> since_, last_;
public:
    explicit Presence(double away=2., double back=2., double gap=1.5): away_(away),back_(back),gap_(gap) {
        if (!std::isfinite(away)||!std::isfinite(back)||!std::isfinite(gap)||away<0||back<0||gap<=0) throw Fault("invalid timing");
    }
    void delays(double away,double back,double now){
        if(!std::isfinite(away)||!std::isfinite(back)||away<0||back<0)throw Fault("invalid timing");
        if(away!=away_||back!=back_){away_=away;back_=back;update({},now);}
    }
    Flag state() const { return state_; }
    Flag update(Flag raw, double now) {
        if (!std::isfinite(now)||(last_ && now<*last_)) throw Fault("invalid timestamp");
        if (!raw || (last_ && now-*last_>gap_)) { state_.reset(); candidate_.reset(); since_.reset(); }
        last_=now;
        if (!raw) return {};
        if (candidate_!=raw) { candidate_=raw; since_=now; }
        if (state_!=raw && now-*since_>=(*raw?back_:away_)) { state_=raw; return state_; }
        return {};
    }
};
// Signature is computed by the capture adapter. Duplicate frames are UNKNOWN, never absent.
class CameraEvidence {
    Presence timer_; double threshold_; std::optional<std::string> signature_; double changed_=0.;
public:
    explicit CameraEvidence(double away=2., double back=2.,double threshold=.35):timer_(away,back),threshold_(threshold){if(!std::isfinite(threshold)||threshold<.15||threshold>.8)throw Fault("invalid confidence threshold");}
    void delays(double away,double back,double now){timer_.delays(away,back,now);}
    void threshold(double value,double now){
        if(!std::isfinite(value)||value<.15||value>.8)throw Fault("invalid confidence threshold");
        if(value!=threshold_){threshold_=value;timer_.update({},now);}
    }
    Evidence sample(double now, const std::string& signature, double score) {
        if (signature.empty()) throw CameraInterrupted("camera unavailable");
        if (signature_ && *signature_==signature) {
            timer_.update({},now);
            if (now-changed_>=3.) throw CameraInterrupted("possible frozen camera");
            return {now,{},{}};
        }
        signature_=signature; changed_=now;
        if (!std::isfinite(score)||score<0||score>1) throw Fault("invalid score");
        bool raw=score>=threshold_; timer_.update(raw,now); return {now,raw,timer_.state()};
    }
};
struct Snapshot { std::string scene; bool muted; bool operator==(const Snapshot&) const = default; };
struct Api {
    virtual ~Api()=default;
    virtual Snapshot snapshot(const std::string& mic)=0;
    virtual void mute(const std::string& mic,bool value)=0;
    virtual void scene(const std::string& id)=0;
};
class Controller {
    Api& api_; std::function<Evidence()> evidence_; std::function<double()> clock_; std::function<void()> settle_;
    std::string mic_,brb_; Snapshot original_,expected_;
    bool away_=false, dirty_=false, suspended_=false, armed_=false, blocked_=false;
    std::function<void(bool)> risk_;
    bool hold_=false, mic_owned_=false;
    Advanced advanced_;
    std::string reason_;
    void hold(std::string reason){hold_=true;reason_=std::move(reason);}
    void relinquish(){
        if((away_||mic_owned_)&&risk_)risk_(false);
        away_=false;mic_owned_=false;
    }
    void adopt(const Snapshot& s){original_=expected_=s;}
    void manual(const Snapshot& s,const Evidence& e){
        bool was_away=away_, scene_changed=s.scene!=expected_.scene;
        // A verified app mute survives a scene-only override, but never an
        // observable microphone override or a manually selected BRB.
        bool retain=mic_owned_&&s.muted&&expected_.muted&&s.scene!=brb_&&!advanced_.excludes(s.scene);
        if(retain){away_=false;}else relinquish();
        adopt(s);
        if(advanced_.excludes(s.scene))hold("Excluded scene - monitoring only");
        else if(s.scene==brb_)hold("Manual BRB - monitoring only");
        else if(was_away||hold_||(scene_changed&&(e.raw!=Flag(true)||e.confirmed!=Flag(true))))hold("Manual override - waiting for confirmed presence");
    }
    Evidence fresh() { auto e=evidence_(); auto now=clock_(); if(!std::isfinite(e.time)||!std::isfinite(now)||e.time>now||now-e.time>1.5) throw CameraInterrupted("stale evidence"); return e; }
    void require(bool person) { auto e=fresh(); if(e.raw!=Flag(person)||e.confirmed!=Flag(person)) throw Fault("presence changed during transition"); }
    void check() { if(api_.snapshot(mic_)!=expected_) throw ManualRead("Stream state changed before command"); }
    template<class Action> void write(Snapshot target,bool person,Action action) {
        check(); require(person); if(!dirty_&&risk_)risk_(true); dirty_=true; action(); settle_();
        if(api_.snapshot(mic_)!=target) throw Fault("write not verified");
        expected_=std::move(target); require(person);
    }
public:
    Controller(Api& api,std::function<Evidence()> evidence,std::function<double()> clock,std::function<void()> settle,std::string mic,Snapshot initial,std::string brb,std::function<void(bool)> risk={},Advanced advanced={}):api_(api),evidence_(std::move(evidence)),clock_(std::move(clock)),settle_(std::move(settle)),mic_(std::move(mic)),brb_(std::move(brb)),original_(std::move(initial)),expected_(original_),risk_(std::move(risk)),advanced_(std::move(advanced)) {
        if(mic_.empty()||brb_.empty()||original_.scene.empty()||brb_==original_.scene) throw Fault("invalid selection");
    }
    void arm() { if(suspended_||armed_) throw Fault("cannot rearm controller"); try { check(); require(true); armed_=true; } catch(const Temporary&) { suspended_=true; throw; } catch(...) { suspended_=true; blocked_=true; throw; } }
    void set_advanced(const Advanced& value){advanced_=value;}
    bool away() const { return away_; }
    std::string status() const {return hold_?reason_:away_?"Active - BRB, microphone muted":"Active - normal stream";}
    bool recoverable() const { return !blocked_&&!dirty_&&!away_&&!mic_owned_&&expected_==original_; }
    // This is deliberately not serialized. A process restart cannot prove
    // ownership and must retain the existing durable safety hold.
    struct OwnedBrb {Snapshot original,expected;bool mic_owned;};
    std::optional<OwnedBrb> owned_brb() const {
        if(!armed_||blocked_||dirty_||hold_||!away_||expected_.scene!=brb_||
           !expected_.muted||original_.scene==brb_||mic_owned_==original_.muted||
           advanced_.excludes(original_.scene)||advanced_.excludes(brb_))return {};
        return OwnedBrb{original_,expected_,mic_owned_};
    }
    void resume_owned(const OwnedBrb& saved){
        if(armed_||suspended_||saved.original!=original_||saved.expected.scene!=brb_||
           !saved.expected.muted||saved.mic_owned==saved.original.muted||
           advanced_.excludes(saved.original.scene)||advanced_.excludes(brb_))
            throw Fault("Cannot safely resume previous BRB");
        if(api_.snapshot(mic_)!=saved.expected)throw Fault("Scene or microphone changed during camera recovery");
        auto e=fresh();
        if(!e.raw||e.confirmed!=e.raw)throw CameraInterrupted("Waiting for fresh confirmed presence during BRB recovery");
        expected_=saved.expected;mic_owned_=saved.mic_owned;away_=true;armed_=true;
        // Do not clear the safety journal or dispatch any command here.
    }
    void tick() {
        if(suspended_||!armed_) throw Fault("not armed");
        try {
            fresh();
            Snapshot observed;
            try{observed=api_.snapshot(mic_);}catch(const MissingMic&){
                relinquish();hold("Microphone unavailable in this scene - monitoring only");return;
            }
            auto e=fresh();
            if(observed!=expected_){manual(observed,e);return;}
            if(advanced_.excludes(observed.scene)&&!away_){relinquish();hold("Excluded scene - monitoring only");return;}
            if(hold_){
                if(observed.scene==brb_){reason_="Manual BRB - monitoring only";return;}
                if(e.raw==Flag(true)&&e.confirmed==Flag(true)){
                    if(mic_owned_&&observed.muted){
                        write({observed.scene,false},true,[&]{api_.mute(mic_,false);});
                        adopt(expected_);mic_owned_=false;
                        if(risk_)risk_(false);dirty_=false;
                    }else{adopt(observed);mic_owned_=false;}
                    hold_=false;reason_.clear();
                }
                return;
            }
            if(!away_&&e.raw==Flag(false)&&e.confirmed==Flag(false)) {
                if(!expected_.muted){write({original_.scene,true},false,[&]{api_.mute(mic_,true);});mic_owned_=true;}
                write({brb_,true},false,[&]{api_.scene(brb_);}); away_=true;
            } else if(away_&&e.raw==Flag(true)&&e.confirmed==Flag(true)) {
                write({original_.scene,true},true,[&]{api_.scene(original_.scene);});
                if(mic_owned_) write({original_.scene,false},true,[&]{api_.mute(mic_,false);});mic_owned_=false;
                away_=false;
            }
            if(dirty_&&!away_&&!mic_owned_&&expected_==original_&&risk_)risk_(false);
            dirty_=false;
        } catch(const ManualRead&) {
            if(dirty_){suspended_=true;blocked_=true;throw Fault("Scene or microphone changed during a dispatched command; review Streamlabs");}
            // No write dispatched: resample instead of disabling automation.
        } catch(const Temporary&) { suspended_=true; throw; } catch(...) { suspended_=true; blocked_=true; throw; }
    }
    void pause() { suspended_=true; blocked_=true; }
};
}
