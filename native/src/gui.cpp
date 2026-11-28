#include <wx/wx.h>
#include <wx/choicdlg.h>
#include <wx/taskbar.h>
#include <wx/scrolwin.h>
#include <wx/utils.h>
#include <wx/notifmsg.h>
#include <wx/artprov.h>
#include <wx/config.h>
#include <wx/checklst.h>
#include <wx/slider.h>
#include <wx/settings.h>
#include <filesystem>
#include <ctime>
#include <wx/spinctrl.h>
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/snglinst.h>
#include <windows.h>
#include <psapi.h>
#include "win_camera.hpp"
#include "preview_gate.hpp"
#include "startup_policy.hpp"
#include "status_presentation.hpp"
#include <wx/dcclient.h>
#include "updater.hpp"
#include "update_version.hpp"
#include <shellapi.h>
#include <fstream>
#include <cstdint>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cstring>
using namespace std::chrono_literals;
namespace {
std::string utf8(const wxString& s){return s.ToStdString(wxConvUTF8);}
wxString wxs(const std::string& s){return wxString::FromUTF8(s.c_str());}
double clock_now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Prefs {sp::Settings settings;std::wstring device;bool boot=true,resume=true,dirty=false,approved_setup=false;};
void load_advanced(wxConfig& c,sp::Advanced& a){
 long fps=2,confidence=35,hotkey=0;c.Read("advanced/fps",&fps,2L);c.Read("advanced/confidence",&confidence,35L);c.Read("advanced/hotkey",&hotkey,0L);
 a.fps=int(std::clamp(fps,1L,5L));a.confidence=int(std::clamp(confidence,15L,80L));a.hotkey=int(std::clamp(hotkey,0L,5L));
 c.Read("advanced/boxes",&a.boxes,true);c.Read("advanced/notifications",&a.notifications,true);c.Read("advanced/indicators",&a.indicators,true);c.Read("advanced/logging",&a.logging,true);
 try{auto v=sp::j::parse(utf8(c.Read("advanced/excluded","[]")));for(auto& item:v.as_array())if(item.is_string())a.excluded.emplace_back(item.as_string().c_str());}catch(const std::exception&){}
 a.normalize();
}
void save_advanced(wxConfig& c,const sp::Advanced& a){
 c.Write("advanced/fps",long(a.fps));c.Write("advanced/confidence",long(a.confidence));c.Write("advanced/hotkey",long(a.hotkey));c.Write("advanced/boxes",a.boxes);c.Write("advanced/notifications",a.notifications);c.Write("advanced/indicators",a.indicators);c.Write("advanced/logging",a.logging);
 sp::j::array ids;for(auto& id:a.excluded)ids.emplace_back(id);c.Write("advanced/excluded",wxs(sp::j::serialize(ids)));
}
Prefs load(){wxConfig c("StreamPresence");Prefs p;p.settings.source=utf8(c.Read("source",""));p.settings.mic=utf8(c.Read("mic",""));p.settings.brb=utf8(c.Read("brb",""));c.Read("away",&p.settings.away,0.);c.Read("back",&p.settings.back,0.);p.device=c.Read("device","").ToStdWstring();c.Read("boot",&p.boot,true);c.Read("resume",&p.resume,true);c.Read("dirty",&p.dirty,false);c.Read("approved_setup",&p.approved_setup,c.HasEntry("resume")&&p.resume&&!p.dirty&&!p.device.empty());
 if(!std::isfinite(p.settings.away)||p.settings.away<0||p.settings.away>30)p.settings.away=0.;
 if(!std::isfinite(p.settings.back)||p.settings.back<0||p.settings.back>30)p.settings.back=0.;
 load_advanced(c,p.settings.advanced);p.settings.advanced.away=p.settings.away;p.settings.advanced.back=p.settings.back;return p;}
void save(const Prefs& p){wxConfig c("StreamPresence");c.Write("source",wxs(p.settings.source));c.Write("mic",wxs(p.settings.mic));c.Write("brb",wxs(p.settings.brb));c.Write("away",p.settings.away);c.Write("back",p.settings.back);c.Write("device",wxString(p.device));c.Write("boot",p.boot);c.Write("resume",p.resume);c.Write("dirty",p.dirty);c.Write("approved_setup",p.approved_setup);save_advanced(c,p.settings.advanced);c.Flush();}
bool set_boot(bool on){HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return false;LONG result;
 if(on){std::wstring cmd=L"\""+wxStandardPaths::Get().GetExecutablePath().ToStdWstring()+L"\" --startup";result=RegSetValueExW(key,L"StreamPresence",0,REG_SZ,reinterpret_cast<const BYTE*>(cmd.c_str()),static_cast<DWORD>((cmd.size()+1)*sizeof(wchar_t)));}
 else{result=RegDeleteValueW(key,L"StreamPresence");if(result==ERROR_FILE_NOT_FOUND)result=ERROR_SUCCESS;}RegCloseKey(key);return result==ERROR_SUCCESS;}
// Separate durable journal: do not share wxConfig between GUI and worker.
// A power loss during a normal session need not invalidate approved setup.
constexpr wchar_t risk_key[]=L"Software\\StreamerPresence\\Safety";
bool pending_transition(){HKEY key;auto opened=RegOpenKeyExW(HKEY_CURRENT_USER,risk_key,0,KEY_QUERY_VALUE,&key);if(opened==ERROR_FILE_NOT_FOUND||opened==ERROR_PATH_NOT_FOUND)return false;if(opened!=ERROR_SUCCESS)return true;DWORD data=0,size=sizeof(data),type=0;auto result=RegQueryValueExW(key,L"TransitionPending",nullptr,&type,reinterpret_cast<BYTE*>(&data),&size);RegCloseKey(key);if(result==ERROR_FILE_NOT_FOUND)return false;return result!=ERROR_SUCCESS||type!=REG_DWORD||size!=sizeof(data)||data!=0;}
void mark_transition(bool pending){HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,risk_key,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)throw sp::Fault("Cannot save automation safety state");DWORD data=pending?1:0;auto result=RegSetValueExW(key,L"TransitionPending",0,REG_DWORD,reinterpret_cast<const BYTE*>(&data),sizeof(data));if(result==ERROR_SUCCESS)result=RegFlushKey(key);RegCloseKey(key);if(result!=ERROR_SUCCESS)throw sp::Fault("Cannot persist automation safety state");}
class Main;
class Tray final:public wxTaskBarIcon {Main& owner_;public:explicit Tray(Main& owner);wxMenu* CreatePopupMenu() override;};
class Main final:public wxFrame {
 Prefs prefs_=load();wxScrolledWindow* panel_;wxStaticText *status_,*hint_,*status_heading_;
 wxPanel* status_panel_=nullptr;wxPanel* status_accent_=nullptr;
 std::string displayed_status_="Waiting for Streamlabs";wxString hint_text_;int status_width_=-1;
wxChoice *source_,*mic_,*brb_;wxSpinCtrlDouble *away_,*back_;wxButton *discover_,*start_,*confirm_,*pause_,*advanced_button_;wxStaticText* update_status_;wxStaticBitmap* preview_;
 wxSlider *fps_=nullptr,*confidence_=nullptr;
 wxStaticText *fps_label_=nullptr,*confidence_label_=nullptr;
 void refresh_detector_controls(){
  const auto& a=prefs_.settings.advanced;
  fps_->SetValue(a.fps);confidence_->SetValue(a.confidence);
  fps_label_->SetLabel(wxString::Format("Detection FPS: %d (2 recommended)",a.fps));
  confidence_label_->SetLabel(wxString::Format("Detection sensitivity: %d%% confidence (35%% recommended)",a.confidence));
 }
 void detection_changed(){
  if(closing_||installing_)return;
  auto& a=prefs_.settings.advanced;
  int fps=fps_->GetValue(),confidence=confidence_->GetValue();
  if(a.fps==fps&&a.confidence==confidence)return;
  a.fps=fps;a.confidence=confidence;
  refresh_detector_controls();
  if(live_advanced_)live_advanced_->request(a);
  save(prefs_);
 }wxTimer timer_;Tray tray_;
 std::mutex mutex_;std::string message_;std::optional<sp::Discovery> result_;cv::Mat image_;float score_value_=0.;bool image_new_=false;std::uint64_t image_generation_=0,shown_generation_=0;std::wstring device_;sp::PreviewGate gate_;std::jthread job_;std::atomic_bool busy_{false},cancel_{false},faulted_{false};bool discovering_=false,closing_=false,session_=false,notified_=false,manual_notified_=false;std::vector<sp::Item> sources_,mics_,scenes_,all_scenes_;
 std::jthread update_job_;std::mutex update_mutex_;std::optional<sp::updates::Release> latest_;std::filesystem::path installer_;std::string update_message_;std::atomic_bool checking_update_{false};bool installing_=false, update_offered_=false, update_accepted_=false;
 void update_result(std::string text){std::lock_guard lock(update_mutex_);update_message_=std::move(text);}
 void check_update(){
  if(checking_update_||installing_)return;if(update_job_.joinable())update_job_.join();checking_update_=true;
  update_result("");
  update_job_=std::jthread([this](std::stop_token stop){try{auto r=sp::updates::check(stop);std::lock_guard lock(update_mutex_);latest_=std::move(r);update_message_="";}catch(const std::exception&){update_result("");}checking_update_=false;});
 }
 void click_update(){
  if(checking_update_||installing_)return;std::optional<sp::updates::Release> r;{std::lock_guard lock(update_mutex_);r=latest_;}
  if(!r)return;
  if(pending_transition()){warning_notice("update_pending","Update","Finish the current BRB or microphone transition before updating.");return;}
  if(!confirmation("update_"+wxs(r->version),"Update available","Streamer Presence "+wxs(r->version)+" is available. Install it now? Automation will stop briefly. Only update while you are offline.","Update now","Later",true))return;
  if(closing_)return;
  update_accepted_=true;
  if(update_job_.joinable())update_job_.join();checking_update_=true;update_result("Downloading and verifying update...");
  update_job_=std::jthread([this,r=*r](std::stop_token stop){try{auto file=sp::updates::download(r,stop);std::lock_guard lock(update_mutex_);installer_=std::move(file);update_message_="Installer verified";}catch(const std::exception&){update_result("Update download or verification failed; existing version unchanged");}checking_update_=false;});
 }
 void update_tick(){
  std::string text;bool available=false,ready=false;{std::lock_guard lock(update_mutex_);text=update_message_;available=latest_.has_value();ready=!installer_.empty();}
  if(update_accepted_&&!text.empty()){wrapped_label(update_status_,wxs(text),std::max(80,panel_->GetClientSize().GetWidth()-FromDIP(32)));update_status_->Show();}else update_status_->Hide();
  if(sp::updates::should_offer(available,checking_update_,update_offered_,pending_transition(),closing_||installing_||advanced_open_)){
   update_offered_=true; // before the modal dialog: nested GUI events must not re-offer it
   click_update();
  }
  if(ready&&!installing_&&!closing_){if(pending_transition()){std::lock_guard lock(update_mutex_);std::error_code ec;std::filesystem::remove_all(installer_.parent_path(),ec);installer_.clear();update_message_="Update deferred: automation transition in progress";return;}
    installing_=true;cancel_=true;gate_.invalidate();
  }
  if(installing_&&!busy_&&!closing_){
    std::filesystem::path file;{std::lock_guard lock(update_mutex_);file=std::move(installer_);installer_.clear();}
    if(pending_transition()){std::error_code ec;std::filesystem::remove_all(file.parent_path(),ec);installing_=false;update_result("Update cancelled: check scene and microphone");return;}
    auto result=ShellExecuteW(reinterpret_cast<HWND>(GetHandle()),L"open",file.c_str(),nullptr,file.parent_path().c_str(),SW_SHOWNORMAL);
    if(reinterpret_cast<INT_PTR>(result)<=32){std::error_code ec;std::filesystem::remove_all(file.parent_path(),ec);installing_=false;update_result("Could not start installer; existing version unchanged");if(prefs_.resume&&!faulted_)launch(true);return;}
    closing_=true;Hide();
  }
 }
 wxIcon tray_base_;int tray_state_=-1,registered_hotkey_=0;bool advanced_open_=false;std::atomic_bool pause_requested_{false},pause_ack_{false};std::shared_ptr<sp::LiveAdvanced> live_advanced_;
 std::atomic_bool reconfigure_requested_{false},reconfigure_ready_{false};
 std::optional<sp::Settings> source_draft_;
 bool reconnect_paused_=false;

 std::filesystem::path log_path_;std::mutex log_mutex_;std::atomic_bool logging_{true};
 void log(const std::string& message){
  if(!logging_||log_path_.empty())return;try{
   std::lock_guard lock(log_mutex_);std::error_code ec;std::filesystem::create_directories(log_path_.parent_path(),ec);if(ec)return;
   auto size=std::filesystem::file_size(log_path_,ec);if(!ec&&size>=256*1024){
    for(int i=2;i>=1;--i){auto dst=log_path_;dst+=std::to_string(i);auto src=log_path_;if(i>1)src+=std::to_string(i-1);ec.clear();std::filesystem::remove(dst,ec);ec.clear();std::filesystem::rename(src,dst,ec);}
   }
   auto line=message.substr(0,512);for(auto& c:line)if(c=='\r'||c=='\n')c=' ';
   std::ofstream out(log_path_,std::ios::app);out<<std::time(nullptr)<<" "<<line<<'\n';
  }catch(...){}
 }
 void wrapped_label(wxStaticText* label,const wxString& raw,int max_width){
  wxClientDC dc(label);dc.SetFont(label->GetFont());
  auto width=[&](const wxString& text){wxCoord w=0,h=0;dc.GetTextExtent(text,&w,&h);return int(w);};
  max_width=std::max(20,max_width);
  wxString result,line;
  auto finish=[&]{result+=line;result+="\n";line.clear();};
  for(size_t i=0;i<raw.length();++i){
   wxUniChar ch=raw[i];if(ch=='\r')continue;if(ch=='\n'){finish();continue;}
   line+=ch;
   if(width(line)<=max_width||line.length()==1)continue;
   int split=line.Find(' ',true);
   if(split>0){wxString tail=line.Mid(size_t(split)+1);line=line.Left(size_t(split));finish();line=tail;}
   else{wxString tail=line.Right(1);line.RemoveLast();finish();line=tail;}
  }
  result+=line;label->SetLabelText(result);
  wxCoord w=0,h=0;dc.GetMultiLineTextExtent(result.empty()?wxString(" "):result,&w,&h);
  label->SetMinSize(wxSize(1,std::max(int(h),label->GetCharHeight())));
 }
 void refresh_status(const std::string& msg,bool force=false){
  int available=std::max(80,panel_->GetClientSize().GetWidth()-FromDIP(32));
  if(!force&&displayed_status_==msg&&available==status_width_)return;
  displayed_status_=msg;status_width_=available;auto state=sp::present_status(msg);
  wxColour accent;
  switch(state.tone){
   case sp::StatusTone::normal:accent=wxColour(36,176,100);break;
   case sp::StatusTone::brb:accent=wxColour(232,172,40);break;
   case sp::StatusTone::manual:accent=wxColour(64,128,226);break;
   case sp::StatusTone::warning:accent=wxColour(184,100,43);break;
   default:accent=wxColour(142,142,142);break;
  }
  status_accent_->SetBackgroundColour(accent);status_accent_->Refresh();
  int inner=std::max(20,available-FromDIP(36));
  wrapped_label(status_heading_,wxs(state.heading),inner);wrapped_label(status_,wxs(state.detail),inner);
  if(hint_->IsShown())wrapped_label(hint_,hint_text_,available);
  status_panel_->InvalidateBestSize();panel_->InvalidateBestSize();status_panel_->Layout();
 }
 void post(std::string s){bool changed;{std::lock_guard lock(mutex_);changed=message_!=s;message_=s;}if(changed)log(s);}
 void tray_state(const std::string& msg){
  if(!tray_.IsIconInstalled()||!tray_base_.IsOk())return;
  int state=!prefs_.settings.advanced.indicators?0:msg.rfind("Active - BRB",0)==0?2:msg.rfind("Active - ",0)==0?1:msg.find("Manual")!=std::string::npos||msg.find("Excluded scene")!=std::string::npos||msg.find("Microphone unavailable")!=std::string::npos?3:4;
  if(state==tray_state_)return;
  wxIcon icon=tray_base_;
  if(state){wxImage img=wxBitmap(tray_base_).ConvertToImage();if(img.IsOk()){
    img=img.Scale(32,32,wxIMAGE_QUALITY_HIGH);if(!img.HasAlpha())img.InitAlpha();img.SetMask(false);
    const unsigned char colors[][3]={{0,0,0},{36,176,100},{232,172,40},{64,128,226},{142,142,142}};
    for(int y=16;y<32;++y)for(int x=16;x<32;++x){int d=(x-24)*(x-24)+(y-24)*(y-24);if(d<=49){if(d>=36)img.SetRGB(x,y,255,255,255);else img.SetRGB(x,y,colors[state][0],colors[state][1],colors[state][2]);img.SetAlpha(x,y,255);}}
    icon.CopyFromBitmap(wxBitmap(img));
  }}
  if(tray_.SetIcon(icon,"Streamer Presence - "+wxs(msg.substr(0,80))))tray_state_=state;
 }
 bool register_hotkey(int value){
  if(value==registered_hotkey_)return true;int old=registered_hotkey_;
  if(old)UnregisterHotKey(8201);registered_hotkey_=0;
  if(value&&!RegisterHotKey(8201,wxMOD_CONTROL|wxMOD_ALT,WXK_F8+value-1)){
   if(old&&RegisterHotKey(8201,wxMOD_CONTROL|wxMOD_ALT,WXK_F8+old-1))registered_hotkey_=old;
   return false;
  }registered_hotkey_=value;return true;
 }
 void toggle_hotkey(){
  if(advanced_open_||closing_||installing_)return;
  if(busy_&&session_&&!cancel_){pause();return;}
  if(!busy_)show_window();
 }
 void warning_notice(const wxString& key,const wxString& title,const wxString& text){
  wxConfig c("StreamPresence");bool hidden=false;c.Read("confirmations/warn_"+key,&hidden,false);if(hidden)return;
  wxDialog dialog(this,wxID_ANY,title,wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE);
  auto* body=new wxBoxSizer(wxVERTICAL);auto* label=new wxStaticText(&dialog,wxID_ANY,text);label->Wrap(400);body->Add(label,0,wxALL|wxEXPAND,12);
  auto* buttons=new wxBoxSizer(wxHORIZONTAL);buttons->AddStretchSpacer();auto* ok=new wxButton(&dialog,wxID_OK,"OK");constexpr int dismiss_id=8302;
  auto* dismiss=new wxButton(&dialog,dismiss_id,"Don't show again");buttons->Add(ok,0,wxRIGHT,8);buttons->Add(dismiss);ok->SetDefault();dismiss->Bind(wxEVT_BUTTON,[&dialog](wxCommandEvent&){dialog.EndModal(dismiss_id);});
  body->Add(buttons,0,wxALL|wxEXPAND,12);dialog.SetSizerAndFit(body);
  if(dialog.ShowModal()==dismiss_id){c.Write("confirmations/warn_"+key,true);c.Flush();}
 }
 bool confirmation(const wxString& key,const wxString& title,const wxString& message,const wxString& accept,const wxString& reject,bool update=false){
  wxConfig c("StreamPresence");bool suppressed=false;c.Read("confirmations/"+key,&suppressed,false);
  if(suppressed)return !update;
  wxDialog dialog(this,wxID_ANY,title,wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE);
  auto* body=new wxBoxSizer(wxVERTICAL);auto* label=new wxStaticText(&dialog,wxID_ANY,message);label->Wrap(400);body->Add(label,0,wxEXPAND|wxALL,12);
  auto* buttons=new wxBoxSizer(wxHORIZONTAL);auto* yes=new wxButton(&dialog,wxID_OK,accept);auto* no=new wxButton(&dialog,wxID_CANCEL,reject);constexpr int dismiss_id=8301;auto* dismiss=new wxButton(&dialog,dismiss_id,update?"Don't show this version again":"Don't show again");
  buttons->AddStretchSpacer();buttons->Add(no,0,wxRIGHT,8);buttons->Add(yes,0,wxRIGHT,8);buttons->Add(dismiss,0);
  if(update||key=="enable")no->SetDefault();else{no->Hide();yes->SetDefault();}
  dialog.SetEscapeId(wxID_CANCEL);
  dismiss->Bind(wxEVT_BUTTON,[&dialog](wxCommandEvent&){dialog.EndModal(dismiss_id);});
  body->Add(buttons,0,wxEXPAND|wxALL,12);dialog.SetSizerAndFit(body);
  int result=dialog.ShowModal();
  auto decision=sp::confirm_decision(result==wxID_OK?sp::ConfirmChoice::proceed:result==dismiss_id?sp::ConfirmChoice::dismiss:sp::ConfirmChoice::cancel,update);
  if(decision.remember){c.Write("confirmations/"+key,true);c.Flush();}
  return decision.proceed;
 }
 void advanced_settings(){
  if(advanced_open_||closing_||installing_)return;advanced_open_=true;
  auto a=prefs_.settings.advanced;
  wxDialog dialog(this,wxID_ANY,"Advanced settings",wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
  auto* body=new wxBoxSizer(wxVERTICAL);
  auto check=[&](const wxString& label,bool value){auto* w=new wxCheckBox(&dialog,wxID_ANY,label);w->SetValue(value);body->Add(w,0,wxLEFT|wxRIGHT|wxBOTTOM,8);return w;};
  auto* boot=check("Start with Windows",prefs_.boot);
  auto* resume=check("Automatically enable automation on launch",prefs_.resume);
  auto* boxes=check("Show person detection box",a.boxes);auto* notices=check("Tray notifications",a.notifications);auto* indicators=check("Tray icon status indicators",a.indicators);auto* logging=check("Local diagnostic logging (no images or audio)",a.logging);
  body->Add(new wxStaticText(&dialog,wxID_ANY,"Global pause/resume hotkey"),0,wxALL,8);
  wxArrayString keys;keys.Add("Unassigned");for(int i=8;i<=12;++i)keys.Add(wxString::Format("Ctrl + Alt + F%d",i));
  auto* hotkey=new wxChoice(&dialog,wxID_ANY,wxDefaultPosition,wxDefaultSize,keys);hotkey->SetSelection(a.hotkey);body->Add(hotkey,0,wxEXPAND|wxLEFT|wxRIGHT,8);
  body->Add(new wxStaticText(&dialog,wxID_ANY,"Excluded scenes (no automatic scene or mic changes)"),0,wxALL,8);
  auto entries=all_scenes_;for(const auto& id:a.excluded)if(std::none_of(entries.begin(),entries.end(),[&](const auto& v){return v.id==id;}))entries.push_back({id,"Saved scene (currently unavailable)"});
  wxArrayString labels;for(auto& scene:entries)labels.Add(wxs(scene.name));
  auto* scenes=new wxCheckListBox(&dialog,wxID_ANY,wxDefaultPosition,wxSize(350,100),labels);for(unsigned i=0;i<entries.size();++i)scenes->Check(i,a.excludes(entries[i].id));body->Add(scenes,1,wxEXPAND|wxLEFT|wxRIGHT,8);
  auto* logs=new wxButton(&dialog,wxID_ANY,"Open diagnostic log folder");body->Add(logs,0,wxALL,8);logs->Bind(wxEVT_BUTTON,[this](auto&){std::error_code ec;std::filesystem::create_directories(log_path_.parent_path(),ec);if(!ec)wxLaunchDefaultApplication(wxString(log_path_.parent_path().wstring()));});
  
  bool restore_confirmations=false;
  auto* defaults=new wxButton(&dialog,wxID_ANY,"Restore defaults");body->Add(defaults,0,wxLEFT|wxBOTTOM,8);
  defaults->Bind(wxEVT_BUTTON,[=,&restore_confirmations](auto&){restore_confirmations=true;boot->SetValue(true);resume->SetValue(true);boxes->SetValue(true);notices->SetValue(true);indicators->SetValue(true);logging->SetValue(true);hotkey->SetSelection(0);for(unsigned i=0;i<scenes->GetCount();++i)scenes->Check(i,false);});
  auto* action_row=new wxBoxSizer(wxHORIZONTAL);action_row->AddStretchSpacer();
  auto* cancel_button=new wxButton(&dialog,wxID_CANCEL,"Cancel");auto* ok_button=new wxButton(&dialog,wxID_OK,"OK");
  action_row->Add(cancel_button,0,wxRIGHT,8);action_row->Add(ok_button,0);ok_button->SetDefault();dialog.SetEscapeId(wxID_CANCEL);
  body->Add(action_row,0,wxEXPAND|wxALL,8);dialog.SetSizerAndFit(body);
  if(dialog.ShowModal()==wxID_OK){
   if(restore_confirmations){wxConfig c("StreamPresence");c.DeleteGroup("confirmations");c.Flush();}
   if(restore_confirmations){a.fps=2;a.confidence=35;}a.boxes=boxes->GetValue();a.notifications=notices->GetValue();a.indicators=indicators->GetValue();a.logging=logging->GetValue();a.hotkey=hotkey->GetSelection();a.excluded.clear();for(unsigned i=0;i<entries.size();++i)if(scenes->IsChecked(i))a.excluded.push_back(entries[i].id);a.normalize();
   if(!register_hotkey(a.hotkey)){a.hotkey=registered_hotkey_;warning_notice("hotkey_conflict","Hotkey","This hotkey is already in use. Choose another combination.");}
   if(boot->GetValue()!=prefs_.boot){
    if(set_boot(boot->GetValue()))prefs_.boot=boot->GetValue();
    else warning_notice("startup_change","Startup","Windows did not allow the startup change.");
   }
   prefs_.resume=resume->GetValue();
   prefs_.settings.advanced=a;refresh_detector_controls();if(live_advanced_)live_advanced_->request(a);logging_=a.logging;tray_state_=-1;save(prefs_);log("Advanced settings saved");
   
  }
  advanced_open_=false;
 }

 void fill(wxChoice* choice,const std::vector<sp::Item>& entries,const std::string& saved,const std::string& match){choice->Clear();int select=wxNOT_FOUND;for(size_t i=0;i<entries.size();++i){choice->Append(wxs(entries[i].name));if(entries[i].id==saved)select=int(i);}if(select==wxNOT_FOUND){for(size_t i=0;i<entries.size();++i)if(wxs(entries[i].name).Lower().Contains(wxs(match))){select=int(i);break;}}if(select==wxNOT_FOUND&&entries.size()==1)select=0;choice->SetSelection(select);}
 void discovery(){if(busy_)return;if(job_.joinable())job_.join();discovering_=true;busy_=true;post("Looking for Streamlabs...");job_=std::jthread([this]{try{sp::Tcp tcp;sp::Streamlabs api(tcp);auto d=api.discover();std::lock_guard lock(mutex_);result_=std::move(d);}catch(const std::exception& e){post(std::string("Open Streamlabs Desktop and click Refresh. ")+e.what());}busy_=false;});}
 void launch(bool automatic,bool configure=false,bool stay_paused=false,std::string previous_source={}){if(busy_)return;if(job_.joinable())job_.join();auto cfg=prefs_.settings;cfg.advanced.away=cfg.away;cfg.advanced.back=cfg.back;cfg.previous_source=std::move(previous_source);
 live_advanced_=std::make_shared<sp::LiveAdvanced>(cfg.advanced);cfg.live=live_advanced_;auto expected=prefs_.device;pause_requested_=stay_paused;pause_ack_=false;reconfigure_requested_=false;reconfigure_ready_=false;std::string model=utf8(wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath()+"/models/object_detection_nanodet_2022nov.onnx");
  cancel_=false;gate_.reset(automatic);shown_generation_=0;faulted_=false;session_=true;discovering_=false;busy_=true;post("Preparing Streamlabs...");
  job_=std::jthread([this,cfg,expected,model,automatic,configure]{try{sp::SessionHooks h;
    h.connect=[](){return std::make_unique<sp::Tcp>();};h.risk=mark_transition;h.discovered=[this](sp::Discovery d){std::lock_guard lock(mutex_);result_=std::move(d);};h.clock=clock_now;h.cancelled=[this]{return cancel_.load();};h.paused=[this]{return pause_requested_.load();};
    h.reconfigure=[this]{if(!reconfigure_requested_||pending_transition()||cancel_)return false;reconfigure_ready_=true;return true;};h.approved=[this]{return gate_.approved();};h.invalidate_preview=[this]{gate_.invalidate();};
    h.wait=[this](double seconds){auto until=clock_now()+seconds;while(!cancel_&&clock_now()<until)std::this_thread::sleep_for(50ms);};h.status=[this](const std::string& s){pause_ack_=s=="Paused";post(s);};
    h.health_report=[this](bool hourly){
     if(!hourly)return; // successful minute probes are intentionally silent
     try{
      PROCESS_MEMORY_COUNTERS_EX mem{};mem.cb=sizeof(mem);
      DWORD handles=0;FILETIME created{},exited{},kernel{},user{};
      auto proc=GetCurrentProcess();
      std::string report="Hourly watchdog: camera and Streamlabs healthy";
      if(GetProcessMemoryInfo(proc,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem)))
       report+="; working_set_bytes="+std::to_string(mem.WorkingSetSize)+"; private_bytes="+std::to_string(mem.PrivateUsage);
      if(GetProcessHandleCount(proc,&handles))report+="; handles="+std::to_string(handles);
      if(GetProcessTimes(proc,&created,&exited,&kernel,&user)){
       auto ticks=[](FILETIME t){return (static_cast<unsigned long long>(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
       report+="; cpu_seconds="+std::to_string((ticks(kernel)+ticks(user))/10000000.);
      }
      log(report);
     }catch(...){} // diagnostics may never stop automation
    };
    h.capture=[this,model,pinned=expected](const sp::Settings& settings) mutable->std::unique_ptr<sp::Feed>{auto list=sp::virtual_devices();auto chosen=sp::resolve_device(list,pinned);if(chosen.match==sp::DeviceMatch::missing)throw sp::CameraInterrupted("Selected virtual camera not found in Windows");if(chosen.match!=sp::DeviceMatch::unique)throw sp::Fault("Virtual camera identity is ambiguous; choose a camera again");auto d=list.at(chosen.position);pinned=d.identity;{std::lock_guard lock(mutex_);device_=d.identity;}auto generation=gate_.invalidate();return std::make_unique<sp::CameraFeed>(settings,d,model,[this,generation](const cv::Mat& img,float score){if(!gate_.publish(generation,clock_now()))return;std::lock_guard lock(mutex_);image_=img.clone();score_value_=score;image_generation_=generation;image_new_=true;});};
    sp::run_session(cfg,h,!automatic||configure);if(!reconfigure_ready_)post("Paused");
   }catch(const std::exception& e){faulted_=true;post(std::string("Paused: ")+e.what());}gate_.invalidate();busy_=false;});
 }
 void start(){if(busy_)return;auto s=source_->GetSelection(),m=mic_->GetSelection(),b=brb_->GetSelection();if(s<0||m<0||b<0){warning_notice("sources","Setup","Choose the webcam source, microphone, and BRB scene.");return;}
  if(!confirmation("setup","Confirm setup","Streamer Presence will configure and start the official virtual webcam. This may change what it outputs. Do not use a virtual camera that another app depends on. Check the preview before enabling scene and microphone control. Keep Streamlabs offline for this test build.","Continue","Cancel"))return;
  std::wstring selected;
  try {
   auto list=sp::virtual_devices();
   if(list.empty()){warning_notice("camera_missing","Camera setup","No supported virtual camera found. Install the Streamlabs virtual webcam in its settings and refresh.");return;}
   std::size_t choice=0;auto saved=sp::resolve_device(list,prefs_.device);
   if(!prefs_.device.empty()&&saved.match==sp::DeviceMatch::unique)choice=saved.position;
   else if(list.size()>1){
    wxArrayString labels;
    for(const auto& d:list)labels.Add(wxString(d.name)+wxString::Format(" (device %d)",d.index));
    wxSingleChoiceDialog dialog(this,"Choose the virtual camera carrying your Streamlabs webcam. Check the live preview before enabling automation.","Select virtual camera",labels);
    auto previous=sp::resolve_device(list,prefs_.device);
    if(previous.match==sp::DeviceMatch::unique)dialog.SetSelection(static_cast<int>(previous.position));
    if(dialog.ShowModal()!=wxID_OK||dialog.GetSelection()==wxNOT_FOUND)return;
    choice=static_cast<std::size_t>(dialog.GetSelection());
   }
   selected=list.at(choice).identity;
   if(selected.empty()||sp::resolve_device(list,selected).match!=sp::DeviceMatch::unique)throw sp::Fault("Windows reported duplicate camera identities. Select a different virtual camera.");
  }catch(const std::exception& e){warning_notice("camera_error","Camera setup",wxs(e.what()));return;}
  prefs_.settings.source=sources_.at(s).id;prefs_.settings.mic=mics_.at(m).id;prefs_.settings.brb=scenes_.at(b).id;prefs_.settings.away=away_->GetValue();prefs_.settings.back=back_->GetValue();prefs_.device=selected;prefs_.approved_setup=false;save(prefs_);launch(false);
 }
 void confirm(){
  if(!busy_&&prefs_.approved_setup&&!pending_transition()&&!prefs_.device.empty()){launch(true);return;}
  if(!busy_||cancel_||!gate_.can_approve(shown_generation_,clock_now()))return;auto generation=shown_generation_;if(!confirmation("enable","Enable automation","Does the preview show only your intended webcam? Automation can mute the selected microphone and switch scenes. Verify the microphone exists in both scenes. Enable only when ready.","Enable","Cancel"))return;
  if(cancel_||!gate_.approve(generation,clock_now())){warning_notice("preview_changed","Preview","The camera changed or stopped during confirmation. Check the current preview and confirm again.");return;}
  {std::lock_guard lock(mutex_);prefs_.device=device_;}prefs_.approved_setup=true;prefs_.dirty=false;save(prefs_);}
 void manual_notice(const wxString& message){
  if(!prefs_.settings.advanced.notifications||!tray_.IsIconInstalled())return;
#if wxUSE_TASKBARICON_BALLOONS
  tray_.ShowBalloon("Streamer Presence",message,4000,wxICON_INFORMATION);
#else
  wxNotificationMessage note("Streamer Presence",message,this);note.Show(4);
#endif
 }
 void timing_changed(){
  double away=away_->GetValue(),back=back_->GetValue();
  if(!std::isfinite(away)||!std::isfinite(back)||away<0||back<0||away>30||back>30)return;
  if(away==prefs_.settings.away&&back==prefs_.settings.back)return;
  prefs_.settings.away=away;prefs_.settings.back=back;prefs_.settings.advanced.away=away;prefs_.settings.advanced.back=back;
  if(live_advanced_)live_advanced_->request(prefs_.settings.advanced);save(prefs_);
 }
 void apply_source_draft(){
  if(!source_draft_||busy_||closing_||installing_)return;
  if(pending_transition()||!prefs_.approved_setup){source_draft_.reset();return;}
  auto old=prefs_.settings.source;auto selected=*source_draft_;source_draft_.reset();
  prefs_.settings.source=selected.source;prefs_.settings.mic=selected.mic;prefs_.settings.brb=selected.brb;save(prefs_);
  launch(true,true,reconnect_paused_,old);
 }
 void source_changed(){
  if(!prefs_.approved_setup||closing_||installing_||cancel_||faulted_)return;
  auto s=source_->GetSelection(),m=mic_->GetSelection(),b=brb_->GetSelection();if(s<0||m<0||b<0)return;
  auto draft=prefs_.settings;draft.source=sources_.at(s).id;draft.mic=mics_.at(m).id;draft.brb=scenes_.at(b).id;
  if(draft.source==prefs_.settings.source&&draft.mic==prefs_.settings.mic&&draft.brb==prefs_.settings.brb){source_draft_.reset();reconfigure_requested_=false;return;}
  source_draft_=draft;reconnect_paused_=is_paused()||!busy_;
  if(busy_){reconfigure_requested_=true;return;}
  if(pending_transition()){source_draft_.reset();post("Check scene and microphone before enabling automation: previous transition may be incomplete.");return;}
  apply_source_draft();
 }
 void tick(){std::optional<sp::Discovery> d;std::string msg;cv::Mat img;float sc=0;std::uint64_t generation=0;{std::lock_guard lock(mutex_);msg=message_;if(result_){d=std::move(result_);result_.reset();}if(image_new_){img=image_.clone();sc=score_value_;generation=image_generation_;image_new_=false;}}
  bool manual=msg.find("Manual BRB")!=std::string::npos||msg.find("Manual override")!=std::string::npos||msg.find("Microphone unavailable")!=std::string::npos||msg.find("Selected microphone is not available")!=std::string::npos||msg.find("Excluded scene")!=std::string::npos;
  bool automatic=msg.rfind("Active - ",0)==0;
  if(manual&&!manual_notified_){manual_notified_=true;manual_notice("Manual control on. Automatic scene switching is on hold.");}
  else if(automatic&&manual_notified_){manual_notified_=false;manual_notice("Manual control off. Automatic presence control resumed.");}
  if(!msg.empty()){refresh_status(msg);tray_state(msg);}else refresh_status(displayed_status_);
  if(d){all_scenes_=d->scenes;sources_=d->video;mics_=d->mics;scenes_.clear();for(auto& s:d->scenes)if(s.id!=d->active||s.id==prefs_.settings.brb)scenes_.push_back(s);auto selection=source_draft_.value_or(prefs_.settings);
   fill(source_,sources_,selection.source,"webcam");fill(mic_,mics_,selection.mic,"mic");fill(brb_,scenes_,selection.brb,"brb");
   if(d->install!="installed"){hint_text_="In Streamlabs, open Settings > Virtual Webcam and install the official virtual webcam. Then click Refresh.";hint_->Show();refresh_status(displayed_status_,true);}else hint_->Hide();if(!session_)post((prefs_.dirty||pending_transition())?"Check scene and microphone before enabling automation: previous transition may be incomplete.":"Streamlabs connected. Review setup selections.");}
  if(!img.empty()&&img.isContinuous()){wxImage w(img.cols,img.rows);std::memcpy(w.GetData(),img.data,img.total()*img.elemSize());preview_->SetBitmap(wxBitmap(w));shown_generation_=generation;}
  if(shown_generation_&&!gate_.current(shown_generation_,clock_now())){shown_generation_=0;preview_->SetBitmap(wxBitmap(320,180));}
  bool busy=busy_;if(!busy&&job_.joinable()){job_.join();if(session_){session_=false;pause_requested_=false;pause_ack_=false;live_advanced_.reset();prefs_.dirty=false;if(faulted_){prefs_.approved_setup=false;source_draft_.reset();reconfigure_requested_=false;reconfigure_ready_=false;}save(prefs_);}}if(!busy&&reconfigure_ready_&&!faulted_&&!closing_&&!installing_){
   reconfigure_ready_=false;reconfigure_requested_=false;apply_source_draft();busy=busy_;
   if(!busy)post("Paused");
  }
  if(source_draft_&&busy&&!reconfigure_ready_){refresh_status(is_paused()&&pending_transition()?"Resume automation to finish the current BRB before applying source changes.":"Source change queued - waiting for a safe transition.");}
  update_tick();if(closing_&&!busy){Destroy();return;}
  discover_->Enable(!busy);start_->SetLabel("Prepare webcam");start_->Show(!prefs_.approved_setup&&!busy);start_->Enable(!busy&&!sources_.empty()&&!mics_.empty()&&!scenes_.empty());confirm_->Enable((!busy&&prefs_.approved_setup&&!pending_transition())||(busy&&session_&&gate_.can_approve(shown_generation_,clock_now())&&!cancel_));confirm_->Show(!prefs_.approved_setup||!busy);pause_->SetLabel(is_paused()?"Resume automation":"Pause automation");pause_->Enable(can_pause());for(auto* w:std::vector<wxWindow*>{source_,mic_,brb_})w->Enable((!busy||prefs_.approved_setup)&&!reconfigure_ready_&&!closing_&&!installing_);
  away_->Enable(!closing_&&!installing_);back_->Enable(!closing_&&!installing_);fps_->Enable(!closing_&&!installing_);confidence_->Enable(!closing_&&!installing_);panel_->Layout();panel_->FitInside();}
public:
 explicit Main(bool startup,bool smoke=false):wxFrame(nullptr,wxID_ANY,"Streamer Presence",wxDefaultPosition,wxSize(550,760),wxDEFAULT_FRAME_STYLE & ~(wxMINIMIZE_BOX|wxMAXIMIZE_BOX)),timer_(this),tray_(*this){SetMinSize({420,480});panel_=new wxScrolledWindow(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxVSCROLL);panel_->SetScrollRate(0,12);auto* layout=new wxBoxSizer(wxVERTICAL);auto add=[&](wxWindow* w,int flags=wxEXPAND|wxBOTTOM,int border=8){layout->Add(w,0,flags,border);};
  status_panel_=new wxPanel(panel_,wxID_ANY);status_panel_->SetMinSize(wxSize(1,-1));
  auto bg=wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);auto fg=wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
  auto blend=[](int a,int b){return (a*95+b*5)/100;};
  status_panel_->SetBackgroundColour(wxColour(blend(bg.Red(),fg.Red()),blend(bg.Green(),fg.Green()),blend(bg.Blue(),fg.Blue())));
  status_accent_=new wxPanel(status_panel_,wxID_ANY);status_accent_->SetMinSize(wxSize(FromDIP(4),1));status_accent_->SetBackgroundColour(wxColour(142,142,142));
  status_heading_=new wxStaticText(status_panel_,wxID_ANY,"Connecting",wxDefaultPosition,wxDefaultSize,wxST_NO_AUTORESIZE);
  status_=new wxStaticText(status_panel_,wxID_ANY,"Waiting for Streamlabs Desktop.",wxDefaultPosition,wxDefaultSize,wxST_NO_AUTORESIZE);
  status_heading_->SetForegroundColour(fg);status_->SetForegroundColour(fg);
  auto status_font=status_heading_->GetFont();status_font.SetWeight(wxFONTWEIGHT_BOLD);status_heading_->SetFont(status_font);
  auto detail_font=status_->GetFont();detail_font.SetPointSize(std::max(8,detail_font.GetPointSize()-1));status_->SetFont(detail_font);
  status_heading_->SetMinSize(wxSize(1,status_heading_->GetCharHeight()));status_->SetMinSize(wxSize(1,status_->GetCharHeight()));
  auto* content=new wxBoxSizer(wxVERTICAL);content->Add(status_heading_,0,wxEXPAND|wxBOTTOM,FromDIP(3));content->Add(status_,0,wxEXPAND);
  auto* status_layout=new wxBoxSizer(wxHORIZONTAL);status_layout->Add(status_accent_,0,wxEXPAND);status_layout->Add(content,1,wxEXPAND|wxALL,FromDIP(10));status_panel_->SetSizer(status_layout);add(status_panel_,wxEXPAND|wxBOTTOM,FromDIP(12));hint_=new wxStaticText(panel_,wxID_ANY,"",wxDefaultPosition,wxDefaultSize,wxST_NO_AUTORESIZE);hint_->SetMinSize(wxSize(1,hint_->GetCharHeight()));add(hint_);hint_->Hide();
  discover_=new wxButton(panel_,wxID_ANY,"Refresh Streamlabs sources");add(discover_);auto choice=[&](const wxString& label){add(new wxStaticText(panel_,wxID_ANY,label));auto* c=new wxChoice(panel_,wxID_ANY);c->SetMinSize(wxSize(1,-1));add(c);return c;};source_=choice("Webcam source");mic_=choice("Microphone (not Desktop Audio)");brb_=choice("BRB scene");
  auto* timings=new wxBoxSizer(wxHORIZONTAL);auto delay=[&](const wxString& label,double value){auto* column=new wxBoxSizer(wxVERTICAL);column->Add(new wxStaticText(panel_,wxID_ANY,label));auto* spin=new wxSpinCtrlDouble(panel_,wxID_ANY,"",wxDefaultPosition,wxDefaultSize,wxSP_ARROW_KEYS|wxTE_PROCESS_ENTER,0,30,value,.5);spin->SetDigits(1);column->Add(spin,0,wxEXPAND);timings->Add(column,1,wxEXPAND|wxRIGHT,10);return spin;};away_=delay("Absence delay (seconds)",prefs_.settings.away);back_=delay("Return delay (seconds)",prefs_.settings.back);layout->Add(timings,0,wxEXPAND|wxBOTTOM,8);
  
  fps_label_=new wxStaticText(panel_,wxID_ANY,"Detection FPS");add(fps_label_,wxEXPAND|wxBOTTOM,2);
  fps_=new wxSlider(panel_,wxID_ANY,prefs_.settings.advanced.fps,1,5,wxDefaultPosition,wxDefaultSize,wxSL_HORIZONTAL|wxSL_MIN_MAX_LABELS);add(fps_);
  confidence_label_=new wxStaticText(panel_,wxID_ANY,"Detection sensitivity");add(confidence_label_,wxEXPAND|wxBOTTOM,2);
  confidence_=new wxSlider(panel_,wxID_ANY,prefs_.settings.advanced.confidence,15,80,wxDefaultPosition,wxDefaultSize,wxSL_HORIZONTAL|wxSL_MIN_MAX_LABELS);add(confidence_);
  refresh_detector_controls();
  fps_->Bind(wxEVT_SLIDER,[this](wxCommandEvent&){detection_changed();});
  confidence_->Bind(wxEVT_SLIDER,[this](wxCommandEvent&){detection_changed();});
  preview_=new wxStaticBitmap(panel_,wxID_ANY,wxBitmap(320,180));add(preview_,wxALIGN_CENTER|wxBOTTOM,4);start_=new wxButton(panel_,wxID_ANY,"Prepare webcam");add(start_);confirm_=new wxButton(panel_,wxID_ANY,"Enable automation");pause_=new wxButton(panel_,wxID_ANY,"Pause automation");auto* actions=new wxBoxSizer(wxHORIZONTAL);actions->Add(confirm_,1,wxEXPAND|wxRIGHT,6);actions->Add(pause_,1,wxEXPAND);layout->Add(actions,0,wxEXPAND|wxBOTTOM,8);
  advanced_button_=new wxButton(panel_,wxID_ANY,"Advanced settings");add(advanced_button_);advanced_button_->Bind(wxEVT_BUTTON,[this](auto&){advanced_settings();});
  update_status_=new wxStaticText(panel_,wxID_ANY,"",wxDefaultPosition,wxDefaultSize,wxST_NO_AUTORESIZE);update_status_->SetMinSize(wxSize(1,update_status_->GetCharHeight()));add(update_status_);update_status_->Hide();
  auto* build_label=new wxStaticText(panel_,wxID_ANY,"Version " SP_VERSION);
  auto build_font=build_label->GetFont();build_font.SetPointSize(std::max(8,build_font.GetPointSize()-2));build_label->SetFont(build_font);
  build_label->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));add(build_label,wxALIGN_RIGHT,0);auto* outer=new wxBoxSizer(wxVERTICAL);outer->Add(layout,1,wxEXPAND|wxALL,16);panel_->SetSizer(outer);auto* frame_sizer=new wxBoxSizer(wxVERTICAL);frame_sizer->Add(panel_,1,wxEXPAND);SetSizer(frame_sizer);panel_->FitInside();auto area=wxGetClientDisplayRect();SetSize(std::min(550,area.width),std::min(760,area.height));Centre();panel_->Layout();refresh_status(displayed_status_,true);panel_->Layout();panel_->FitInside();
  discover_->Bind(wxEVT_BUTTON,[this](auto&){discovery();});start_->Bind(wxEVT_BUTTON,[this](auto&){start();});confirm_->Bind(wxEVT_BUTTON,[this](auto&){confirm();});pause_->Bind(wxEVT_BUTTON,[this](auto&){pause();});for(auto* spin:{away_,back_}){
   spin->Bind(wxEVT_SPINCTRLDOUBLE,[this](wxSpinDoubleEvent&){timing_changed();});
   spin->Bind(wxEVT_TEXT_ENTER,[this](wxCommandEvent&){timing_changed();});
   spin->Bind(wxEVT_KILL_FOCUS,[this](wxFocusEvent& e){timing_changed();e.Skip();});
  }
  for(auto* choice:{source_,mic_,brb_})choice->Bind(wxEVT_CHOICE,[this](wxCommandEvent&){source_changed();});
  
  
  Bind(wxEVT_TIMER,[this](auto&){tick();},timer_.GetId());Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent& e){if(e.CanVeto()&&!closing_&&tray_.IsIconInstalled()){Hide();e.Veto();if(!notified_&&prefs_.settings.advanced.notifications){notified_=true;
#if wxUSE_TASKBARICON_BALLOONS
 tray_.ShowBalloon("Streamer Presence","Still running in the system tray. Click the pillow icon to reopen.",5000,wxICON_INFORMATION);
#else
 wxNotificationMessage note("Streamer Presence","Still running in the system tray. Click the pillow icon to reopen.",this);note.Show(5);
#endif
 }}else{cancel_=true;closing_=true;if(busy_&&e.CanVeto()){e.Veto();Hide();}else e.Skip();}});
  wxIcon icon("SP_PILLOW",wxBITMAP_TYPE_ICO_RESOURCE);if(!icon.IsOk())throw sp::Fault("Packaged pillow icon is missing");SetIcon(icon);
  if(smoke){
   refresh_status("Open Streamlabs Desktop and click Refresh. This is a deliberately long connection diagnostic used to verify that the status description wraps inside the existing window width instead of expanding the horizontal scroll area. The remaining controls must stay inside the viewport.",true);
   panel_->Layout();panel_->FitInside();
   if(status_->GetMinSize().GetWidth()!=1||status_->GetMinSize().GetHeight()<=status_->GetCharHeight())throw sp::Fault("Long status message did not wrap");
   refresh_status("Waiting for Streamlabs",true);panel_->Layout();panel_->FitInside();
   wxConfig c("StreamPresence");if(!c.HasEntry("boot")&&!prefs_.boot)throw sp::Fault("Clean-profile startup default is not enabled");
   if(!c.HasEntry("resume")&&!prefs_.resume)throw sp::Fault("Clean-profile auto-enable default is not enabled");
   if(!c.HasEntry("approved_setup")&&!c.HasEntry("resume")&&prefs_.approved_setup)throw sp::Fault("Fresh configuration incorrectly approved");
   if(layout->GetItem(preview_,false)==nullptr||layout->GetItem(status_panel_,false)==nullptr)throw sp::Fault("Preview/status layout is incomplete");
   bool saw_preview=false,saw_status=false;for(auto node=layout->GetChildren().GetFirst();node;node=node->GetNext()){
    auto* item=node->GetData();
    if(item->GetWindow()==preview_)saw_preview=true;
    if(item->GetWindow()==status_panel_){if(saw_preview)throw sp::Fault("Status panel must precede preview");saw_status=true;}
   }
   if(!saw_status)throw sp::Fault("Status panel missing");
   if(layout->GetItem(size_t(0))->GetWindow()!=status_panel_)throw sp::Fault("Status panel must be first");
   if(fps_->GetParent()!=panel_||confidence_->GetParent()!=panel_||
      fps_->GetMin()!=1||fps_->GetMax()!=5||confidence_->GetMin()!=15||confidence_->GetMax()!=80||
      fps_->GetValue()!=prefs_.settings.advanced.fps||confidence_->GetValue()!=prefs_.settings.advanced.confidence)throw sp::Fault("Main detector controls are invalid");
   bool seen_fps=false,seen_conf=false;for(auto node=layout->GetChildren().GetFirst();node;node=node->GetNext()){
    auto* w=node->GetData()->GetWindow();
    if(w==fps_)seen_fps=true;
    if(w==confidence_)seen_conf=true;
    if(w==preview_&&(!seen_fps||!seen_conf))throw sp::Fault("Detection sliders must precede preview");
   }
   if(!seen_fps||!seen_conf)throw sp::Fault("Detection sliders missing");confirm_->Disable();pause_->Disable();start_->Disable();return;}
  tray_base_=icon;logging_=prefs_.settings.advanced.logging;
  log_path_=std::filesystem::path(wxStandardPaths::Get().GetUserLocalDataDir().ToStdWstring())/"diagnostics"/"events.log";
  log("Streamer Presence launched");
  Bind(wxEVT_HOTKEY,[this](wxKeyEvent&){toggle_hotkey();},8201);
  if(!register_hotkey(prefs_.settings.advanced.hotkey)){prefs_.settings.advanced.hotkey=0;save(prefs_);warning_notice("hotkey_unavailable","Hotkey","Saved hotkey is unavailable. Choose another in Advanced settings.");}
  if(!tray_.SetIcon(icon,"Streamer Presence"))Show();if(prefs_.boot&&!set_boot(true)){prefs_.boot=false;save(prefs_);Show();warning_notice("startup_failed","Startup","Windows did not allow automatic startup. You can retry using Start with Windows.");}else if(prefs_.boot)save(prefs_);timer_.Start(150);confirm_->Disable();pause_->Disable();start_->Disable();
  auto mode=sp::launch_mode(prefs_.resume&&prefs_.approved_setup,!prefs_.device.empty()&&!prefs_.settings.source.empty()&&!prefs_.settings.mic.empty()&&!prefs_.settings.brb.empty(),prefs_.dirty||pending_transition());
  if(mode==sp::LaunchMode::review){prefs_.approved_setup=false;save(prefs_);post("Check scene and microphone before enabling automation: previous transition may be incomplete.");Show();}
  if(mode==sp::LaunchMode::automatic)launch(true);else discovery();check_update();
 }
 ~Main() override{if(registered_hotkey_)UnregisterHotKey(8201);log("Streamer Presence closing");if(update_job_.joinable()){update_job_.request_stop();update_job_.join();}cancel_=true;timer_.Stop();tray_.RemoveIcon();if(job_.joinable())job_.join();}
 void show_window(){if(IsIconized())Iconize(false);Show();Raise();}void pause(){
  if(!busy_||!session_||cancel_||closing_||installing_)return;
  if(!gate_.approved()){cancel_=true;gate_.invalidate();post("Stopping setup");return;}
  bool paused=!pause_requested_.load();pause_ack_=false;pause_requested_=paused;
  post(paused?"Pausing":"Resuming automation");
 }
 bool is_paused()const{return pause_requested_.load()&&busy_&&session_&&!cancel_;}
 bool can_pause()const{return busy_&&session_&&!cancel_&&!closing_&&!installing_;}

 void exit_app(){closing_=true;cancel_=true;Hide();if(!busy_&&!job_.joinable())Destroy();}
};
Tray::Tray(Main& owner):owner_(owner){Bind(wxEVT_TASKBAR_LEFT_UP,[this](wxTaskBarIconEvent&){owner_.show_window();});}
wxMenu* Tray::CreatePopupMenu(){auto* m=new wxMenu;m->Append(1001,"Open Streamer Presence");m->Append(1002,owner_.is_paused()?"Resume automation":"Pause automation");m->Enable(1002,owner_.can_pause());m->Append(1003,"Exit");m->Bind(wxEVT_MENU,[this](auto&){owner_.show_window();},1001);m->Bind(wxEVT_MENU,[this](auto&){owner_.pause();},1002);m->Bind(wxEVT_MENU,[this](auto&){owner_.exit_app();},1003);return m;}
class App final:public wxApp{std::unique_ptr<wxSingleInstanceChecker> checker_;bool smoke_=false;int smoke_result_=1;public:bool OnInit()override{
 if(argc>1&&wxString(argv[1])=="--smoke-test") {smoke_=true;std::ofstream report("stream-presence-smoke.log");try{auto* frame=new Main(false,true);frame->Destroy();auto path=utf8(wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath()+"/models/object_detection_nanodet_2022nov.onnx");sp::Detector detector(path);float score=detector.score(cv::Mat::zeros(320,320,CV_8UC3));if(!std::isfinite(score)||score<0.f||score>1.f)throw sp::Fault("invalid synthetic score");report<<"PASS GUI construction and packaged CPU inference, score="<<score<<'\n';smoke_result_=0;}catch(const std::exception& e){report<<"FAIL: "<<e.what()<<'\n';}return true;}
 checker_=std::make_unique<wxSingleInstanceChecker>("StreamPresence-"+wxGetUserId());if(checker_->IsAnotherRunning()){wxMessageBox("Streamer Presence is already running in the system tray.");return false;}bool startup=argc>1&&wxString(argv[1])=="--startup";auto* frame=new Main(startup);SetTopWindow(frame);if(!startup)frame->Show();return true;}int OnRun()override{return smoke_?smoke_result_:wxApp::OnRun();}};
}
wxIMPLEMENT_APP(App);
