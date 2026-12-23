#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <map>
#include <limits>
#include <sstream>
#include <iomanip>
using J=nlohmann::json;
inline const J& field(const J& a,const char* k){static const J nil;auto it=a.is_object()?a.find(k):a.end();return it==a.end()?nil:*it;}
inline std::optional<double> num(const J& a,const char* k){const auto& v=field(a,k);if(!v.is_number())return {};double n=v.get<double>();return std::isfinite(n)&&n>=0?std::optional<double>(n):std::nullopt;}
inline double val(const J& a,const char* k){return num(a,k).value_or(0);}
inline std::string str(const J& a,const char* k){auto& v=field(a,k);return v.is_string()?v.get<std::string>():"";}
inline bool flag(const J& a,const char* k){auto& v=field(a,k);return v.is_boolean()&&v.get<bool>();}
enum class Phase{Waiting,Prefill,Decode};
struct Request {
 std::string model,id,key,detail;Phase phase=Phase::Waiting;double processed=0,total=0,generated=0;
 std::optional<double> rate,cached,cacheTotal,eta,age;
 bool identifiable=false;
 std::optional<double> hit()const{return cached&&cacheTotal&&*cacheTotal>0&&*cached<=*cacheTotal?std::optional<double>(100.0 * *cached / *cacheTotal):std::nullopt;}
};
struct Model{std::string name;double active=0,waiting=0;int p=0,d=0;};
struct View {bool online=false,live=false,loading=false,limited=false;std::string error,version;std::vector<Model> models;std::vector<Request> rows;double active=0,waiting=0;};
inline View parse_view(const J& status,const J& activity){
 View v;v.online=status.is_object()&&str(status,"status")=="ok";if(!v.online){v.error="Invalid status response";return v;}
 v.version=str(status,"version");v.active=val(status,"active_requests");v.waiting=val(status,"waiting_requests");v.loading=val(status,"models_loading")>0;
 auto& root=field(activity,"active_models");auto& models=field(root,"models");v.live=models.is_array();v.limited=!v.live;if(!v.live)return v;
 if(auto n=num(root,"total_active_requests"))v.active=*n;if(auto n=num(root,"total_waiting_requests"))v.waiting=*n;
 for(auto& m:models){
  if(!m.is_object())continue;Model info;info.name=str(m,"id");if(info.name.empty())info.name="unknown";
  info.active=val(m,"active_requests");info.waiting=val(m,"waiting_requests");
  if(flag(m,"is_loading"))v.loading=true;
  for(Phase phase:{Phase::Waiting,Phase::Prefill,Phase::Decode}){
   auto& rows=field(m,phase==Phase::Waiting?"waiting":phase==Phase::Prefill?"prefilling":"generating");
   if(!rows.is_array())continue;int index=0;
   for(auto& a:rows){++index;if(!a.is_object())continue;Request q;
    q.model=info.name;q.id=str(a,"request_id");q.identifiable=!q.id.empty();q.phase=phase;
    q.key=q.model+"\x1f"+(q.identifiable?q.id:("anonymous-"+std::to_string((int)phase)+"-"+std::to_string(index)));
    q.detail=str(a,"phase");q.total=val(a,phase==Phase::Prefill?"total":"prompt_tokens");q.processed=val(a,"processed");q.generated=val(a,"generated_tokens");
    q.age=num(a,phase==Phase::Prefill?"elapsed":"elapsed_seconds");
    q.rate=num(a,phase==Phase::Prefill?"speed":"tokens_per_second");
    q.eta=num(a,"eta");if(phase==Phase::Prefill&&!q.eta&&q.rate&&*q.rate>0&&q.total>q.processed)q.eta=(q.total-q.processed)/ *q.rate;
    q.cached=num(a,"cached_tokens");if(!q.cached)q.cached=num(a,"cache");
    if(q.cached&&q.total>0&&*q.cached<=q.total)q.cacheTotal=q.total;else q.cached.reset();
    if(phase==Phase::Prefill)info.p++;if(phase==Phase::Decode)info.d++;
    // A request ID is stable across phases; keep the most advanced row.
    auto it=std::find_if(v.rows.begin(),v.rows.end(),[&](auto& x){return x.key==q.key;});
    if(it==v.rows.end())v.rows.push_back(std::move(q));else if((int)q.phase>(int)it->phase)*it=std::move(q);
   }
  }
  v.models.push_back(std::move(info));
 }
 return v;
}
struct Carousel {
 std::string selected;std::vector<Request> previous;int64_t since=0;
 void reset(){selected.clear();previous.clear();since=0;}
 size_t index(const View& v)const{for(size_t i=0;i<v.rows.size();i++)if(v.rows[i].key==selected)return i;return v.rows.size();}
 void update(View& v,int64_t now){
  if(!v.online||!v.live||v.rows.empty()){reset();return;}
  std::vector<Request> ordered;std::string newest;double youngest=std::numeric_limits<double>::infinity();
  // Stable order through P->D transitions; retain only explicit request cache counts.
  for(auto& old:previous){
   auto it=std::find_if(v.rows.begin(),v.rows.end(),[&](auto& r){return r.key==old.key;});
   if(it==v.rows.end())continue;
   if(it->identifiable&&!it->cached&&old.identifiable&&old.cached&&old.cacheTotal&&(it->total==0||it->total==*old.cacheTotal)){
    it->cached=old.cached;it->cacheTotal=old.cacheTotal;
   }
   ordered.push_back(*it);
  }
  for(auto& r:v.rows){
   if(std::any_of(ordered.begin(),ordered.end(),[&](auto& x){return x.key==r.key;}))continue;
   ordered.push_back(r);
   double age=r.age.value_or(std::numeric_limits<double>::infinity());
   if(newest.empty()||age<=youngest){newest=r.key;youngest=age;}
  }
  v.rows=std::move(ordered);
  if(!newest.empty()){selected=newest;since=now;}
  else if(index(v)==v.rows.size()){selected=v.rows.front().key;since=now;}
  previous=v.rows;
 }
 void step(const View& v,int direction,int64_t now){
  if(v.rows.empty()){reset();return;}
  auto i=index(v);if(i==v.rows.size())i=0;else if(direction>0)i=(i+1)%v.rows.size();else i=(i+v.rows.size()-1)%v.rows.size();
  selected=v.rows[i].key;since=now;
 }
 void tick(const View& v,int seconds,int64_t now){if(seconds>0&&v.rows.size()>1&&now-since>=int64_t(seconds)*1000)step(v,1,now);}
};

inline std::string one_decimal(double n){std::ostringstream o;o<<std::fixed<<std::setprecision(1)<<n;auto s=o.str();if(s.size()>2&&s.substr(s.size()-2)==".0")s.resize(s.size()-2);return s;}
inline std::string compact_number(double n){
 if(n>=999950)return one_decimal(n/1000000)+"M";
 if(n>=999.95)return one_decimal(n/1000)+"K";
 return one_decimal(n<10?n:std::round(n));
}
inline std::string token_pair(double processed,double total){
 double scale=total>=999950?1000000:total>=999.95?1000:1;
 if(scale>1&&processed>=scale) return one_decimal(processed/scale)+"/"+one_decimal(total/scale)+(scale==1000000?"M":"K");
 return compact_number(processed)+"/"+compact_number(total);
}
