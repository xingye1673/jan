#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <iomanip>
#include <sstream>
#include <atomic>
#include "PluginInterface.h"
#include "metrics.h"
#include "resource.h"
namespace fs = std::filesystem;
using namespace std::chrono;
static HMODULE module=nullptr;
static std::wstring widen(const std::string& s){
 if(s.empty())return {}; int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0);
 if(n<=0)return L"?";std::wstring out(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),out.data(),n);return out;
}
static std::string narrow(const std::wstring& s){
 if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);std::string o(n,'\0');
 WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),o.data(),n,nullptr,nullptr);return o;
}
static std::wstring trim(std::wstring s){auto a=s.find_first_not_of(L" \t\r\n");if(a==std::wstring::npos)return {};return s.substr(a,s.find_last_not_of(L" \t\r\n")-a+1);}
struct Config {std::wstring base,key;int interval=1000,width=410;};
struct Address{std::wstring host,path;INTERNET_PORT port=0;bool tls=false;};
static bool address(std::wstring base,Address& a){
 base=trim(base); if(base.empty()||base.size()>2048||base.find_first_of(L"\r\n?#")!=std::wstring::npos)return false;
 URL_COMPONENTS u{};u.dwStructSize=sizeof(u);u.dwSchemeLength=u.dwHostNameLength=u.dwUserNameLength=u.dwPasswordLength=u.dwUrlPathLength=(DWORD)-1;
 if(!WinHttpCrackUrl(base.c_str(),(DWORD)base.size(),0,&u))return false;
 if((u.nScheme!=INTERNET_SCHEME_HTTP&&u.nScheme!=INTERNET_SCHEME_HTTPS)||!u.dwHostNameLength||u.dwUserNameLength||u.dwPasswordLength)return false;
 a.host.assign(u.lpszHostName,u.dwHostNameLength);a.port=u.nPort;a.tls=u.nScheme==INTERNET_SCHEME_HTTPS;
 a.path=u.dwUrlPathLength?std::wstring(u.lpszUrlPath,u.dwUrlPathLength):L"";
 while(!a.path.empty()&&a.path.back()==L'/')a.path.pop_back();
 if(a.path.size()>=3&&a.path.substr(a.path.size()-3)==L"/v1")a.path.resize(a.path.size()-3);
 return !a.host.empty();
}
static fs::path configPath(){wchar_t p[MAX_PATH]={};if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,p)))throw std::runtime_error("LocalAppData unavailable");return fs::path(p)/L"TrafficMonitor-oMLX"/L"settings.json";}
static std::string encrypt(const std::wstring& key){
 if(key.empty())return {};auto data=narrow(key);
 DATA_BLOB in{(DWORD)data.size(),reinterpret_cast<BYTE*>(data.data())},out{};
 if(!CryptProtectData(&in,L"TrafficMonitor oMLX API Key",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))throw std::runtime_error("DPAPI failed");
 static constexpr char hex[]="0123456789abcdef";std::string s;for(DWORD i=0;i<out.cbData;i++){s+=hex[out.pbData[i]>>4];s+=hex[out.pbData[i]&15];}
 LocalFree(out.pbData);SecureZeroMemory(data.data(),data.size());return s;
}
static std::wstring decrypt(const std::string& s){
 if(s.empty())return {};if(s.size()%2||s.size()>65536)throw std::runtime_error("Invalid DPAPI data");
 auto digit=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;};
 std::vector<BYTE> raw;for(size_t i=0;i<s.size();i+=2){int a=digit(s[i]),b=digit(s[i+1]);if(a<0||b<0)throw std::runtime_error("Invalid DPAPI data");raw.push_back((BYTE)(a*16+b));}
 DATA_BLOB in{(DWORD)raw.size(),raw.data()},out{};if(!CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))throw std::runtime_error("DPAPI failed");
 std::string plain(reinterpret_cast<char*>(out.pbData),out.cbData);SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);auto result=widen(plain);SecureZeroMemory(plain.data(),plain.size());return result;
}
static Config loadConfig(){Config c;try{std::ifstream in(configPath());if(!in)return c;auto j=J::parse(in);c.base=widen(str(j,"base"));c.interval=(int)std::clamp(val(j,"interval"),500.0,30000.0);c.width=(int)std::clamp(val(j,"width"),320.0,650.0);c.key=decrypt(str(j,"key_dpapi"));}catch(...){ }return c;}
static bool saveConfig(const Config& c){
 try{auto p=configPath();fs::create_directories(p.parent_path());auto temp=p;temp+=L".tmp";
 J j={{"base",narrow(c.base)},{"interval",c.interval},{"width",c.width},{"key_dpapi",encrypt(c.key)}};
 {std::ofstream out(temp,std::ios::binary|std::ios::trunc);out<<j.dump(2);out.flush();if(!out)return false;}
 return MoveFileExW(temp.c_str(),p.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;}catch(...){return false;}
}
struct HttpHandle{HINTERNET h=nullptr;explicit HttpHandle(HINTERNET p):h(p){}~HttpHandle(){if(h)WinHttpCloseHandle(h);}HttpHandle(const HttpHandle&)=delete;};
struct Reply{DWORD code=0,error=0;J json;};
static Reply get(const Address& a,const std::wstring& key,const wchar_t* endpoint){
 Reply r;HttpHandle session(WinHttpOpen(L"TrafficMonitor-oMLX/0.1",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
 if(!session.h){r.error=GetLastError();return r;}
 WinHttpSetTimeouts(session.h,1800,1800,1800,2200);
 HttpHandle conn(WinHttpConnect(session.h,a.host.c_str(),a.port,0));if(!conn.h){r.error=GetLastError();return r;}
 auto route=a.path+endpoint;HttpHandle request(WinHttpOpenRequest(conn.h,L"GET",route.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,a.tls?WINHTTP_FLAG_SECURE:0));if(!request.h){r.error=GetLastError();return r;}
 DWORD noRedirect=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES;WinHttpSetOption(request.h,WINHTTP_OPTION_DISABLE_FEATURE,&noRedirect,sizeof(noRedirect));
 std::wstring h=L"Accept: application/json\r\n";if(!key.empty())h+=L"Authorization: Bearer "+key+L"\r\n";
 if(!WinHttpSendRequest(request.h,h.c_str(),(DWORD)-1,WINHTTP_NO_REQUEST_DATA,0,0,0)||!WinHttpReceiveResponse(request.h,nullptr)){r.error=GetLastError();return r;}
 DWORD size=sizeof(r.code);if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&r.code,&size,WINHTTP_NO_HEADER_INDEX)){r.error=GetLastError();return r;}
 if(r.code!=200)return r;
 std::string body;char buf[8192];DWORD read=0;auto start=steady_clock::now();
 do{if(!WinHttpReadData(request.h,buf,sizeof(buf),&read)){r.error=GetLastError();return r;}body.append(buf,read);
 if(body.size()>2*1024*1024||steady_clock::now()-start>seconds(5)){r.error=ERROR_INSUFFICIENT_BUFFER;return r;}}while(read);
 r.json=J::parse(body,nullptr,false);return r;
}
struct State{
 std::mutex mu;std::condition_variable cv;Config cfg;View view;uint64_t revision=0;std::atomic<bool> started{false};
 State():cfg(loadConfig()){}
};
static State& state(){static State* s=new State;return *s;}
static std::string errorText(const Reply& r){
 if(r.code==401||r.code==403)return "Auth failed";
 if(r.code&&r.code!=200)return "HTTP "+std::to_string(r.code);
 if(r.error)return "Network error "+std::to_string(r.error);
 return "Invalid JSON";
}
static void worker(){
 State& s=state();CacheTracker cache;uint64_t last=~uint64_t(0);
 for(;;){
  Config c;uint64_t rev;{std::lock_guard l(s.mu);c=s.cfg;rev=s.revision;}
  if(rev!=last){cache=CacheTracker{};last=rev;}
  View v;
  try{
   Address a;
   if(c.base.empty()){v.error="Configure oMLX";}
   else if(!address(c.base,a)){v.error="Invalid address";}
   else{
    Reply status=get(a,c.key,L"/api/status");
    if(status.code==200&&!status.error&&status.json.is_object()){
     Reply activity=get(a,c.key,L"/admin/api/activity");
     v=parse_view(status.json,activity.code==200&&!activity.error?activity.json:J(),cache);
     if(v.online&&!v.live)v.error="Live activity unavailable: "+errorText(activity);
    }else v.error=errorText(status);
   }
  }catch(...){v=View{};v.error="Monitor error";}
  std::unique_lock l(s.mu);if(rev==s.revision)s.view=std::move(v);
  s.cv.wait_for(l,milliseconds(c.interval),[&]{return rev!=s.revision;});
 }
}
static void start(){
 auto& s=state();bool expected=false;
 if(s.started.compare_exchange_strong(expected,true)){
  HMODULE held=nullptr;
  // The host API has no shutdown callback. Keep the worker's code resident
  // until process exit; it cannot outlive an unloaded DLL.
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&start),&held)){s.started=false;return;}
  try{std::thread(worker).detach();}catch(...){s.started=false;}
 }
}
static View snapshot(){auto& s=state();std::lock_guard l(s.mu);return s.view;}
static std::wstring number(double v,int decimals=0){std::wostringstream o;o<<std::fixed<<std::setprecision(decimals)<<v;return o.str();}
static std::wstring compact(double v){if(v>=1e6)return number(v/1e6,1)+L"M";if(v>=1000)return number(v/1000,v>=10000?0:1)+L"k";return number(v,v>0&&v<10?1:0);}
static std::wstring rate(std::optional<double> v){return v?compact(*v):L"—";}
static std::wstring modelShort(const std::string& m){auto x=widen(m);auto i=x.find_last_of(L"/\\");if(i!=std::wstring::npos)x=x.substr(i+1);return x;}
static std::wstring label(const View& v){
 if(!v.online)return v.error.empty()?L"oMLX · 连接中":L"oMLX · "+widen(v.error);
 const auto& models=v.activeModels.empty()?v.loaded:v.activeModels;
 std::wstring out=L"oMLX";
 if(!models.empty()){out+=L" · "+modelShort(models[0]);if(models.size()>1)out+=L" +"+std::to_wstring(models.size()-1);}
 else if(v.loading)out+=L" · 加载中";else out+=L" · 空闲";
 return out;
}
static std::wstring tooltip(const View& v){
 std::wstring s=label(v);if(!v.online)return s+L"\n在插件管理中打开设置，输入地址及 API Key。";
 s+=L"\n版本 "+widen(v.version)+L" | 活跃 "+number(v.active)+L" | 排队 "+number(v.waiting);
 if(v.limited)s+=L"\n"+widen(v.error)+L"\n实时明细不可用；以下是会话统计。";
 if(v.mem>0)s+=L"\n模型内存 "+number(v.mem/1073741824.,1)+L" GiB"+(v.memMax>0?L" / "+number(v.memMax/1073741824.,1)+L" GiB":L"");
 if(v.sessionHit)s+=L"\n会话缓存："+number(*v.sessionHit,1)+L"% ("+compact(v.cacheTokens)+L" / "+compact(v.promptTokens)+L" tokens)";
 if(v.recentHit)s+=L"\n最近完成请求："+number(*v.recentHit,1)+L"% ("+compact(v.recentCache)+L" / "+compact(v.recentPrompt)+L")";
 if(v.liveHit)s+=L"\n当前预填充缓存："+number(*v.liveHit,1)+L"%";
 else if(v.prefill)s+=L"\n当前请求的缓存 token 数未由接口提供。";
 if(v.historyPrefill||v.historyDecode)s+=L"\n会话均速 P "+rate(v.historyPrefill)+L" / D "+rate(v.historyDecode)+L" t/s";
 for(size_t i=0;i<v.rows.size()&&i<12;i++){auto& r=v.rows[i];s+=L"\n"+modelShort(r.model)+L" · "+(r.prefill?L"P ":L"D ")+rate(r.rate)+L" t/s";
 if(r.prefill&&r.total>0)s+=L" "+number(std::clamp(r.processed/r.total*100,0.,100.))+L"% "+compact(r.processed)+L"/"+compact(r.total);
 if(!r.prefill)s+=L" 已输出 "+compact(r.generated);}
 if(v.rows.size()>12)s+=L"\n…";
 return s;
}
static std::wstring editText(HWND w,int id){int n=GetWindowTextLengthW(GetDlgItem(w,id));std::wstring s(n+1,L'\0');GetDlgItemTextW(w,id,s.data(),n+1);s.resize(n);return s;}
static INT_PTR CALLBACK settingsProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
 if(msg==WM_INITDIALOG){
  auto* c=reinterpret_cast<Config*>(lp);SetWindowLongPtrW(w,DWLP_USER,(LONG_PTR)c);
  SetDlgItemTextW(w,IDC_URL,c->base.c_str());SetDlgItemTextW(w,IDC_KEY,c->key.c_str());SetDlgItemInt(w,IDC_REFRESH,c->interval,FALSE);SetDlgItemInt(w,IDC_WIDTH,c->width,FALSE);
  SendDlgItemMessageW(w,IDC_URL,EM_SETLIMITTEXT,2048,0);SendDlgItemMessageW(w,IDC_KEY,EM_SETLIMITTEXT,4096,0);return TRUE;
 }
 if(msg==WM_COMMAND){
  if(LOWORD(wp)==IDCANCEL){EndDialog(w,IDCANCEL);return TRUE;}
  if(LOWORD(wp)==IDOK){
   auto* c=reinterpret_cast<Config*>(GetWindowLongPtrW(w,DWLP_USER));Config next;
   next.base=trim(editText(w,IDC_URL));next.key=trim(editText(w,IDC_KEY));Address a;
   BOOL b1,b2;next.interval=(int)GetDlgItemInt(w,IDC_REFRESH,&b1,FALSE);next.width=(int)GetDlgItemInt(w,IDC_WIDTH,&b2,FALSE);
   if(!address(next.base,a)||next.key.find_first_of(L"\r\n")!=std::wstring::npos||!b1||!b2||next.interval<500||next.interval>30000||next.width<320||next.width>650){
    MessageBoxW(w,L"请输入有效的 http/https 地址、500–30000 ms 间隔、320–650 px 宽度。",L"oMLX Monitor",MB_OK|MB_ICONWARNING);return TRUE;}
   if(!saveConfig(next)){MessageBoxW(w,L"无法保存设置或加密 Key。请检查本地配置目录权限。",L"oMLX Monitor",MB_OK|MB_ICONERROR);return TRUE;}
   *c=std::move(next);EndDialog(w,IDOK);return TRUE;
  }
 }
 if(msg==WM_CLOSE){EndDialog(w,IDCANCEL);return TRUE;}return FALSE;
}
static ITMPlugin::OptionReturn showOptions(HWND parent){
 Config c;auto& s=state();{std::lock_guard l(s.mu);c=s.cfg;}
 if(DialogBoxParamW(module,MAKEINTRESOURCEW(IDD_SETTINGS),parent,settingsProc,(LPARAM)&c)!=IDOK)return ITMPlugin::OR_OPTION_UNCHANGED;
 {std::lock_guard l(s.mu);s.cfg=std::move(c);s.revision++;s.view=View{};}s.cv.notify_one();start();return ITMPlugin::OR_OPTION_CHANGED;
}
static void drawText(HDC dc,const std::wstring& s,int x,int y,int w,int h,COLORREF color,UINT align=DT_LEFT){
 if(w<=0||h<=0)return;RECT r{x,y,x+w,y+h};SetTextColor(dc,color);DrawTextW(dc,s.c_str(),(int)s.size(),&r,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
}
static void fill(HDC dc,int x,int y,int w,int h,COLORREF color){if(w<=0||h<=0)return;RECT r{x,y,x+w,y+h};HBRUSH b=CreateSolidBrush(color);if(b){FillRect(dc,&r,b);DeleteObject(b);}}
class Item : public IPluginItem{
public:
 const wchar_t* GetItemName() const override{return L"oMLX Monitor";}
 const wchar_t* GetItemId() const override{return L"dot.omlx.monitor.v1";}
 const wchar_t* GetItemLableText() const override{return L"oMLX";}
 const wchar_t* GetItemValueText() const override{static thread_local std::wstring t;t=label(snapshot());return t.c_str();}
 const wchar_t* GetItemValueSampleText() const override{return L"oMLX Qwen4 · 2 active";}
 bool IsCustomDraw() const override{return true;}
 int GetItemWidth() const override{auto& s=state();std::lock_guard l(s.mu);return s.cfg.width;}
 void DrawItem(void* context,int x,int y,int w,int h,bool dark) override{
  if(!context||w<=0||h<=0)return;try{
  auto v=snapshot();HDC dc=(HDC)context;int saved=SaveDC(dc);if(!saved)return;
  IntersectClipRect(dc,x,y,x+w,y+h);SetBkMode(dc,TRANSPARENT);
  COLORREF fg=dark?RGB(231,236,244):RGB(24,34,45),muted=dark?RGB(157,173,190):RGB(79,95,109);
  COLORREF cyan=dark?RGB(91,213,240):RGB(0,111,140),green=dark?RGB(95,224,153):RGB(14,119,73),purple=dark?RGB(195,159,250):RGB(106,58,168),orange=dark?RGB(255,183,90):RGB(166,85,8);
  int pad=std::max(2,h/10),dot=std::max(4,h/5),line=std::max(1,h/2);
  int textSize=std::max(8,h<24?h/2:h/2-1);
  HFONT font=CreateFontW(-textSize,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
  if(font)SelectObject(dc,font);
  COLORREF color=v.online?(v.limited||v.loading?orange:green):orange;
  fill(dc,x+pad,y+(line-dot)/2,dot,dot,color);
  int left=x+pad+dot+pad,right=x+w-pad;
  std::wstring counts=v.online?number(v.active)+L" 活跃 / "+number(v.waiting)+L" 排队":L"双击设置";
  int cw=std::min((right-left)*44/100,textSize*8);
  drawText(dc,label(v),left,y,right-left-cw-pad,line,fg);
  drawText(dc,counts,right-cw,y,cw,line,muted,DT_RIGHT);
  if(v.online){
   auto hit=v.liveHit?v.liveHit:(v.recentHit?v.recentHit:v.sessionHit);
   std::wstring cap=v.liveHit?L"实时缓存 ":v.recentHit?L"近期缓存 ":L"会话缓存 ";
   auto p=v.limited?v.historyPrefill:v.prefill,d=v.limited?v.historyDecode:v.decode;
   std::wstring ptxt=(v.limited?L"P均 ":L"P ")+rate(p)+L" t/s",dtxt=(v.limited?L"D均 ":L"D ")+rate(d)+L" t/s";
   int base=right-x-pad,seg=base*29/100,cacheStart=x+pad+seg*2,cacheW=right-cacheStart;
   drawText(dc,ptxt,x+pad,y+line,seg-pad,h-line,cyan);
   drawText(dc,dtxt,x+pad+seg,y+line,seg-pad,h-line,green);
   std::wstring ct=cap+(hit?number(*hit)+L"%":L"—");
   int bar=hit&&cacheW>110?std::min(cacheW/4,44):0;
   drawText(dc,ct,cacheStart,y+line,cacheW-bar-pad,h-line,purple);
   if(bar){int bh=std::max(3,h/9);int by=y+line+(h-line-bh)/2;fill(dc,right-bar,by,bar,bh,dark?RGB(57,45,79):RGB(222,210,239));fill(dc,right-bar,by,(int)(bar*std::clamp(*hit,0.,100.)/100),bh,purple);}
  }else drawText(dc,L"未获取 oMLX 数据 · 打开设置检查连接",x+pad,y+line,w-pad*2,h-line,muted);
  RestoreDC(dc,saved);if(font)DeleteObject(font);
  }catch(...){}
 }
 int OnMouseEvent(MouseEventType t,int,int,void* parent,int) override{if(t==MT_DBCLICKED){showOptions((HWND)parent);return 1;}return 0;}
};
class Plugin : public ITMPlugin {
 Item item;
public:
 IPluginItem* GetItem(int i) override{return i==0?&item:nullptr;}
 void DataRequired() override{start();}
 void OnInitialize(ITrafficMonitor*) override{start();}
 OptionReturn ShowOptionsDialog(void* p) override{return showOptions((HWND)p);}
 const wchar_t* GetInfo(PluginInfoIndex i) override{
 switch(i){case TMI_NAME:return L"oMLX Monitor";case TMI_DESCRIPTION:return L"实时监控 oMLX 活跃请求、P/D 速度及缓存统计";case TMI_AUTHOR:return L"Josh · Dot";case TMI_COPYRIGHT:return L"2026";case TMI_VERSION:return L"0.1.0";default:return L"";}}
 const wchar_t* GetTooltipInfo() override{static thread_local std::wstring t;t=tooltip(snapshot());return t.c_str();}
};
extern "C" __declspec(dllexport) ITMPlugin* TMPluginGetInstance(){static auto* p=new Plugin;return p;}
BOOL WINAPI DllMain(HINSTANCE h,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){module=h;}return TRUE;}
