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
struct Config {std::wstring base,key;int interval=1000,width=300,carousel=3;};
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
static Config loadConfig(){Config c;try{std::ifstream in(configPath());if(!in)return c;auto j=J::parse(in);c.base=widen(str(j,"base"));c.interval=(int)std::clamp(val(j,"interval"),500.0,30000.0);if(auto w=num(j,"width"))c.width=(int)std::clamp(*w,240.0,650.0);if(!num(j,"layout_version")&&(c.width==380||c.width==410))c.width=300;if(auto seconds=num(j,"carousel_seconds"))c.carousel=(int)std::clamp(*seconds,0.,60.);c.key=decrypt(str(j,"key_dpapi"));}catch(...){ }return c;}
static bool saveConfig(const Config& c){
 try{auto p=configPath();fs::create_directories(p.parent_path());auto temp=p;temp+=L".tmp";
 J j={{"base",narrow(c.base)},{"interval",c.interval},{"width",c.width},{"layout_version",3},{"carousel_seconds",c.carousel},{"key_dpapi",encrypt(c.key)}};
 {std::ofstream out(temp,std::ios::binary|std::ios::trunc);out<<j.dump(2);out.flush();if(!out)return false;}
 return MoveFileExW(temp.c_str(),p.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;}catch(...){return false;}
}
struct HttpHandle{HINTERNET h=nullptr;explicit HttpHandle(HINTERNET p):h(p){}~HttpHandle(){if(h)WinHttpCloseHandle(h);}HttpHandle(const HttpHandle&)=delete;};
struct Reply{DWORD code=0,error=0;J json;};
static Reply get(const Address& a,const std::wstring& key,const wchar_t* endpoint){
 Reply r;HttpHandle session(WinHttpOpen(L"TrafficMonitor-oMLX/0.3",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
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
 std::mutex mu;std::condition_variable cv;Config cfg;View view;Carousel carousel;uint64_t revision=0;std::atomic<bool> started{false};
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
 State& s=state();
 for(;;){
  Config c;uint64_t rev;{std::lock_guard l(s.mu);c=s.cfg;rev=s.revision;}
  View v;
  try{
   Address a;
   if(c.base.empty()){v.error="Configure oMLX";}
   else if(!address(c.base,a)){v.error="Invalid address";}
   else{
    Reply status=get(a,c.key,L"/api/status");
    if(status.code==200&&!status.error&&status.json.is_object()){
     Reply activity=get(a,c.key,L"/admin/api/activity");
     v=parse_view(status.json,activity.code==200&&!activity.error?activity.json:J());
     if(v.online&&!v.live)v.error="Live activity unavailable: "+errorText(activity);
    }else v.error=errorText(status);
   }
  }catch(...){v=View{};v.error="Monitor error";}
  std::unique_lock l(s.mu);if(rev==s.revision){s.carousel.update(v,duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());s.view=std::move(v);}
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
static int64_t nowMs(){return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();}
struct Snapshot { View v; size_t selected=0; };
static Snapshot snapshot(){auto& s=state();std::lock_guard l(s.mu);s.carousel.tick(s.view,s.cfg.carousel,nowMs());return {s.view,s.carousel.index(s.view)}; }
static std::wstring number(double v,int decimals=0){std::wostringstream o;o<<std::fixed<<std::setprecision(decimals)<<v;return o.str();}
static std::wstring compact(double v){return widen(compact_number(v));}
static std::wstring tokenPair(double processed,double total){return widen(token_pair(processed,total));}
static std::wstring rate(std::optional<double> v){return v&&*v>0?compact(*v):L"—";}
static std::wstring modelShort(const std::string& m){auto x=widen(m);auto i=x.find_last_of(L"/\\");if(i!=std::wstring::npos)x=x.substr(i+1);return x;}
static std::wstring shortModel(std::string m){
 auto s=modelShort(m);
 for(auto marker:{L"-INT4",L"-INT8",L"-GPTQ",L"-AWQ",L"-GGUF",L"-MLX",L"-oQ",L"-Q4_",L"-Q5_",L"-Q6_",L"-Q8_"}){
  auto i=s.find(marker);if(i!=std::wstring::npos&&i>5)s=s.substr(0,i);
 }
 return s;
}
static const Request* current(const Snapshot& s){return s.selected<s.v.rows.size()?&s.v.rows[s.selected]:nullptr;}
static std::wstring etaText(std::optional<double> eta){
 if(!eta)return L"—";double d=std::clamp(*eta,0.,86400.);
 if(d<60)return L"≈"+number(std::ceil(d))+L"s";if(d<3600)return L"≈"+number(std::floor(d/60))+L"m"+number(std::fmod(d,60))+L"s";
 return L"≈"+number(d/3600,1)+L"h";
}
static std::wstring label(const Snapshot& snap){
 auto& v=snap.v;if(!v.online)return v.error.empty()?L"连接中":widen(v.error);
 if(auto* q=current(snap))return shortModel(q->model);
 if(v.loading)return L"加载中";if(v.active>0||v.waiting>0)return L"活动请求 "+number(v.active)+L" / 排队 "+number(v.waiting);
 return L"空闲";
}
static std::wstring summary(const Snapshot& s){
 const auto* q=current(s);if(!q)return L"";
 int pos=0,n=0,p=0,d=0,wait=0;
 for(size_t i=0;i<s.v.rows.size();i++){const auto& r=s.v.rows[i];if(r.model!=q->model)continue;n++;if(i==s.selected)pos=n;
  if(r.phase==Phase::Prefill)p++;else if(r.phase==Phase::Decode)d++;else wait++;
 }
 for(auto& m:s.v.models)if(m.name==q->model)wait=std::max(wait,(int)m.waiting);
 std::wstring out;
 auto add=[&](const std::wstring& t){if(!out.empty())out+=L" ";out+=t;};
 if(n>1)add(std::to_wstring(pos)+L"/"+std::to_wstring(n));
 if(p)add(L"P"+std::to_wstring(p));if(d)add(L"D"+std::to_wstring(d));if(wait)add(L"Q"+std::to_wstring(wait));
 int other=0;for(auto& m:s.v.models)if(m.name!=q->model&&(m.active>0||m.waiting>0))other++;
 if(other)add(L"+"+std::to_wstring(other)+L"M");
 return out;
}
static std::wstring rowStatus(const Request& r){
 std::wstring s;
 if(r.phase==Phase::Waiting)s=L"排队 "+(r.age?number(*r.age)+L"s":L"");
 else if(r.phase==Phase::Prefill){
  s=L"P "+(r.total>0?number(std::clamp(r.processed/r.total*100,0.,100.))+L"%":L"—")+L" · "+rate(r.rate)+L" t/s · "+etaText(r.eta);
  if(r.total>0)s+=L" · "+tokenPair(r.processed,r.total)+L" tokens";
 }else {s=L"D "+rate(r.rate)+L" t/s · ↑"+compact(r.generated)+L" tok";if(r.total>0)s+=L" · IN "+compact(r.total);}
 if(auto hit=r.hit())s+=L" · C"+number(*hit,1)+L"% ("+compact(*r.cached)+L"/"+compact(*r.cacheTotal)+L")";
 return s;
}
static std::wstring tooltip(const Snapshot& s){
 const auto& v=s.v;
 if(!v.online)return label(s)+L"\n双击设置，检查服务器地址与 API Key。";
 std::wstring out=L"活跃 "+number(v.active)+L" · 排队 "+number(v.waiting);
 if(v.limited)out+=L"\n实时明细不可用；检查是否使用主 API Key。";
 if(v.rows.empty())return out+(v.loading?L"\n加载中":L"\n无可见活动请求");
 size_t rows=0;for(auto& m:v.models){
  bool shown=false;for(size_t i=0;i<v.rows.size()&&rows<24;i++)if(v.rows[i].model==m.name){
   if(!shown){out+=L"\n"+modelShort(m.name);shown=true;}
   auto& r=v.rows[i];out+=L"\n"+std::wstring(i==s.selected?L"  ▸ ":L"    ")+rowStatus(r);++rows;
  }
 }
 if(v.rows.size()>rows)out+=L"\n…";
 out+=L"\n滚轮切换请求 · 双击设置";
 return out;
}
static std::wstring editText(HWND w,int id){int n=GetWindowTextLengthW(GetDlgItem(w,id));std::wstring s(n+1,L'\0');GetDlgItemTextW(w,id,s.data(),n+1);s.resize(n);return s;}
static INT_PTR CALLBACK settingsProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
 if(msg==WM_INITDIALOG){
  auto* c=reinterpret_cast<Config*>(lp);SetWindowLongPtrW(w,DWLP_USER,(LONG_PTR)c);
  SetDlgItemTextW(w,IDC_URL,c->base.c_str());SetDlgItemTextW(w,IDC_KEY,c->key.c_str());SetDlgItemInt(w,IDC_REFRESH,c->interval,FALSE);SetDlgItemInt(w,IDC_WIDTH,c->width,FALSE);SetDlgItemInt(w,IDC_CAROUSEL,c->carousel,FALSE);
  SendDlgItemMessageW(w,IDC_URL,EM_SETLIMITTEXT,2048,0);SendDlgItemMessageW(w,IDC_KEY,EM_SETLIMITTEXT,4096,0);return TRUE;
 }
 if(msg==WM_COMMAND){
  if(LOWORD(wp)==IDCANCEL){EndDialog(w,IDCANCEL);return TRUE;}
  if(LOWORD(wp)==IDOK){
   auto* c=reinterpret_cast<Config*>(GetWindowLongPtrW(w,DWLP_USER));Config next;
   next.base=trim(editText(w,IDC_URL));next.key=trim(editText(w,IDC_KEY));Address a;
   BOOL b1,b2,b3;next.interval=(int)GetDlgItemInt(w,IDC_REFRESH,&b1,FALSE);next.width=(int)GetDlgItemInt(w,IDC_WIDTH,&b2,FALSE);next.carousel=(int)GetDlgItemInt(w,IDC_CAROUSEL,&b3,FALSE);
   if(!address(next.base,a)||next.key.find_first_of(L"\r\n")!=std::wstring::npos||!b1||!b2||!b3||next.carousel<0||next.carousel>60||next.interval<500||next.interval>30000||next.width<240||next.width>650){
    MessageBoxW(w,L"请输入有效的 http/https 地址、500–30000 ms 间隔、240–650 px 宽度、0–60 秒轮播间隔。",L"oMLX Monitor",MB_OK|MB_ICONWARNING);return TRUE;}
   if(!saveConfig(next)){MessageBoxW(w,L"无法保存设置或加密 Key。请检查本地配置目录权限。",L"oMLX Monitor",MB_OK|MB_ICONERROR);return TRUE;}
   *c=std::move(next);EndDialog(w,IDOK);return TRUE;
  }
 }
 if(msg==WM_CLOSE){EndDialog(w,IDCANCEL);return TRUE;}return FALSE;
}
static ITMPlugin::OptionReturn showOptions(HWND parent){
 Config c;auto& s=state();{std::lock_guard l(s.mu);c=s.cfg;}
 if(DialogBoxParamW(module,MAKEINTRESOURCEW(IDD_SETTINGS),parent,settingsProc,(LPARAM)&c)!=IDOK)return ITMPlugin::OR_OPTION_UNCHANGED;
 {std::lock_guard l(s.mu);s.cfg=std::move(c);s.revision++;s.view=View{};s.carousel.reset();}s.cv.notify_one();start();return ITMPlugin::OR_OPTION_CHANGED;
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
 const wchar_t* GetItemValueSampleText() const override{return L"Qwen4 · 2/3 P1 D2";}
 bool IsCustomDraw() const override{return true;}
 int GetItemWidth() const override{auto& s=state();std::lock_guard l(s.mu);return s.cfg.width;}
 void DrawItem(void* context,int x,int y,int w,int h,bool dark) override{
  if(!context||w<=0||h<=0)return;try{
  auto snap=snapshot();auto& v=snap.v;auto* q=current(snap);HDC dc=(HDC)context;int saved=SaveDC(dc);if(!saved)return;
  IntersectClipRect(dc,x,y,x+w,y+h);SetBkMode(dc,TRANSPARENT);
  COLORREF fg=dark?RGB(232,237,244):RGB(24,34,45),muted=dark?RGB(157,173,190):RGB(79,95,109);
  COLORREF cyan=dark?RGB(91,213,240):RGB(0,111,140),green=dark?RGB(95,224,153):RGB(14,119,73),purple=dark?RGB(195,159,250):RGB(106,58,168),orange=dark?RGB(255,183,90):RGB(166,85,8);
  int pad=std::max(2,h/10),dot=std::max(4,h/5),line=std::max(1,h/2);
  int textSize=std::max(8,h<24?h/2:h/2-1);
  HFONT font=CreateFontW(-textSize,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
  if(font)SelectObject(dc,font);
  COLORREF color=q?(q->phase==Phase::Prefill?cyan:q->phase==Phase::Decode?green:orange):v.online?muted:orange;
  fill(dc,x+pad,y+(line-dot)/2,dot,dot,color);
  int left=x+pad+dot+pad,right=x+w-pad,available=right-left;
  std::wstring counts=q?summary(snap):v.online?(v.active>0||v.waiting>0?L"实时明细":L""):L"双击设置";
  auto measure=[&](const std::wstring& text){SIZE s{};if(!text.empty())GetTextExtentPoint32W(dc,text.c_str(),(int)text.size(),&s);return (int)s.cx;};
  int gap=std::max(2,h/6);
  int cw=std::min(available*55/100,measure(counts));int titleMax=std::max(0,available-cw-(counts.empty()?0:gap));
  auto title=label(snap);int tw=std::min(titleMax,measure(title)+1);
  drawText(dc,title,left,y,tw,line,fg);
  if(!counts.empty())drawText(dc,counts,left+tw+gap,y,std::min(cw,right-left-tw-gap),line,muted);
  int bottom=y+line,bh=h-line,bx=x+pad,bw=w-pad*2;
  if(q){
   struct Part{std::wstring text;COLORREF color;int width;int drop;bool bar=false;};
   std::vector<Part> parts;
   auto add=[&](std::wstring s,COLORREF c,int drop){if(!s.empty()){int sz=measure(s)+1;parts.push_back({std::move(s),c,sz,drop,false});}};
   double fraction=q->total>0?std::clamp(q->processed/q->total,0.,1.):0.;
   auto hit=q->hit();
   if(q->phase==Phase::Prefill){
    add(q->total>0?L"P "+tokenPair(q->processed,q->total):L"P",cyan,0);
    if(q->total>0)parts.push_back({L"",cyan,std::max(12,h),5,true});
    if(q->rate&&*q->rate>0)add(compact(*q->rate)+L"/s",cyan,2);
    if(q->eta&&*q->eta>0)add(etaText(q->eta),muted,4);
   }else if(q->phase==Phase::Decode){
    add(q->rate&&*q->rate>0?L"D "+compact(*q->rate)+L" t/s":L"D",green,0);
    add(L"↑"+compact(q->generated),fg,0);
    if(q->total>0)add(L"IN "+compact(q->total),muted,0);
   }else{
    add(L"排队"+(q->age?L" "+number(*q->age)+L"s":L""),orange,0);
    if(q->total>0)add(L"IN "+compact(q->total),muted,0);
   }
   if(hit)add(L"C"+number(*hit)+L"%",purple,3);
   // Pack adjacent text to measured widths. Keep token counts first; remove
   // optional graphics/fields only when the available device pixels demand it.
   auto used=[&]{int sum=0,count=0;for(auto& part:parts)if(part.width>0){sum+=part.width;++count;}return sum+std::max(0,count-1)*gap;};
   if(used()>bw)gap=std::max(2,h/12);
   for(int priority=5;priority>=2&&used()>bw;--priority)for(auto& part:parts)if(part.drop==priority&&used()>bw)part.width=0;
   int pos=bx;for(auto& part:parts){if(part.width<=0)continue;int room=right-pos;if(room<=0)break;int width=std::min(part.width,room);
    if(part.bar){int barH=std::max(3,h/11),by=bottom+(bh-barH)/2;fill(dc,pos,by,width,barH,dark?RGB(45,66,76):RGB(201,222,229));fill(dc,pos,by,(int)(width*fraction),barH,cyan);}
    else drawText(dc,part.text,pos,bottom,width,bh,part.color);
    pos+=width+gap;
   }
  }else if(v.online&&v.limited)drawText(dc,L"实时详情不可用 · 检查主 Key",bx,bottom,bw,bh,orange);
  else if(v.online&&v.loading)drawText(dc,L"模型加载中…",bx,bottom,bw,bh,muted);
  else if(v.online&&(v.active>0||v.waiting>0))drawText(dc,L"等待请求明细…",bx,bottom,bw,bh,muted);
  else if(!v.online)drawText(dc,L"检查连接设置",bx,bottom,bw,bh,muted);
  RestoreDC(dc,saved);if(font)DeleteObject(font);
  }catch(...){}
 }
 int OnMouseEvent(MouseEventType t,int,int,void* parent,int) override{if(t==MT_DBCLICKED){showOptions((HWND)parent);return 1;}if(t==MT_WHEEL_UP||t==MT_WHEEL_DOWN){auto& s=state();{std::lock_guard l(s.mu);s.carousel.step(s.view,t==MT_WHEEL_UP?-1:1,nowMs());}if(parent)InvalidateRect((HWND)parent,nullptr,FALSE);return 1;}return 0;}
};
class Plugin : public ITMPlugin {
 Item item;
public:
 IPluginItem* GetItem(int i) override{return i==0?&item:nullptr;}
 void DataRequired() override{start();}
 void OnInitialize(ITrafficMonitor*) override{start();}
 OptionReturn ShowOptionsDialog(void* p) override{return showOptions((HWND)p);}
 const wchar_t* GetInfo(PluginInfoIndex i) override{
 switch(i){case TMI_NAME:return L"oMLX Monitor";case TMI_DESCRIPTION:return L"实时监控 oMLX 活跃请求、P/D 速度及缓存统计";case TMI_AUTHOR:return L"Josh · Dot";case TMI_COPYRIGHT:return L"2026";case TMI_VERSION:return L"0.3.0";default:return L"";}}
 const wchar_t* GetTooltipInfo() override{static thread_local std::wstring t;t=tooltip(snapshot());return t.c_str();}
};
extern "C" __declspec(dllexport) ITMPlugin* TMPluginGetInstance(){static auto* p=new Plugin;return p;}
BOOL WINAPI DllMain(HINSTANCE h,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){module=h;}return TRUE;}
