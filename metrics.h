#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
using J = nlohmann::json;
inline const J& field(const J& a,const char* k){ static const J empty; auto it=a.is_object()?a.find(k):a.end();return it==a.end()?empty:*it; }
inline std::optional<double> num(const J& a,const char* k){ const auto& v=field(a,k);if(!v.is_number())return {};double n=v.get<double>();return std::isfinite(n)&&n>=0?std::optional<double>(n):std::nullopt; }
inline double val(const J& a,const char* k){return num(a,k).value_or(0);}
inline std::string str(const J& a,const char* k){const auto& v=field(a,k);return v.is_string()?v.get<std::string>():"";}
inline bool flag(const J& a,const char* k){const auto& v=field(a,k);return v.is_boolean()&&v.get<bool>();}
struct Request { std::string model,id; bool prefill=false; double processed=0,total=0,generated=0;std::optional<double> rate,cache; };
struct View {
    bool online=false, live=false, loading=false, limited=false; std::string error,version;
    std::vector<std::string> loaded,activeModels;
    std::vector<Request> rows;
    std::optional<double> prefill,decode,historyPrefill,historyDecode,sessionHit,recentHit,liveHit;
    double active=0,waiting=0,loadedCount=0,cacheTokens=0,promptTokens=0,recentCache=0,recentPrompt=0,mem=0,memMax=0;
};
struct CacheTracker {
    bool seen=false; double prompt=0,cached=0,uptime=0,recentPrompt=0,recentCached=0;
    void apply(const J& a,View& v){
        auto p=num(a,"total_prompt_tokens"),c=num(a,"total_cached_tokens");
        double u=val(a,"uptime_seconds");
        if(!p||!c||*c>*p){seen=false;recentPrompt=recentCached=0;return;}
        v.promptTokens=*p;v.cacheTokens=*c;
        if(*p>0)v.sessionHit=*c / *p*100;
        if(!seen||*p<prompt||*c<cached||u<uptime)recentPrompt=recentCached=0;
        else if(*p>prompt){
            double dp=*p-prompt,dc=*c-cached;
            if(dc<=dp){recentPrompt=dp;recentCached=dc;}else recentPrompt=recentCached=0;
        }
        seen=true;prompt=*p;cached=*c;uptime=u;
        if(recentPrompt>0){v.recentPrompt=recentPrompt;v.recentCache=recentCached;v.recentHit=recentCached/recentPrompt*100;}
    }
};
inline View parse_view(const J& status,const J& activity,CacheTracker& cache){
    View v;v.online=status.is_object()&&str(status,"status")=="ok";
    if(!v.online){v.error="Invalid status response";return v;}
    v.version=str(status,"version");
    v.active=val(status,"active_requests");v.waiting=val(status,"waiting_requests");
    v.loadedCount=val(status,"models_loaded");v.loading=val(status,"models_loading")>0;
    v.mem=val(status,"model_memory_used");v.memMax=val(status,"model_memory_max");
    v.historyPrefill=num(status,"avg_prefill_tps");v.historyDecode=num(status,"avg_generation_tps");
    auto& loaded=field(status,"loaded_models");if(loaded.is_array())for(auto& a:loaded)if(a.is_string())v.loaded.push_back(a.get<std::string>());
    cache.apply(status,v);
    const J& activityRoot=field(activity,"active_models");
    const J& models=field(activityRoot,"models");
    v.live=models.is_array();v.limited=!v.live;
    if(!v.live)return v;
    if(auto n=num(activityRoot,"total_active_requests"))v.active=*n;
    if(auto n=num(activityRoot,"total_waiting_requests"))v.waiting=*n;
    if(auto n=num(activityRoot,"model_memory_used"))v.mem=*n;
    if(auto n=num(activityRoot,"model_memory_max"))v.memMax=*n;
    bool allCached=true; double liveCached=0,liveTotal=0;int prefillRows=0;
    for(auto& m:models){
        if(!m.is_object())continue;
        auto model=str(m,"id"); if(model.empty())model="unknown";
        if(std::find(v.loaded.begin(),v.loaded.end(),model)==v.loaded.end())v.loaded.push_back(model);
        if(flag(m,"is_loading"))v.loading=true;
        bool active=val(m,"active_requests")>0||val(m,"waiting_requests")>0;
        for(bool prefill:{true,false}){
            const auto& rows=field(m,prefill?"prefilling":"generating");
            if(!rows.is_array())continue;
            for(auto& a:rows){
                if(!a.is_object())continue;
                Request r;r.model=model;r.id=str(a,"request_id");r.prefill=prefill;
                r.total=val(a,prefill?"total":"prompt_tokens");r.processed=val(a,"processed");
                r.generated=val(a,"generated_tokens");r.rate=num(a,prefill?"speed":"tokens_per_second");
                r.cache=num(a,"cached_tokens");
                if(prefill){
                    prefillRows++;
                    if(r.cache&&r.total>0&&*r.cache<=r.total){liveCached+=*r.cache;liveTotal+=r.total;}else allCached=false;
                }
                auto& sum=prefill?v.prefill:v.decode;
                if(r.rate)sum=sum.value_or(0)+*r.rate;
                v.rows.push_back(std::move(r));active=true;
            }
        }
        if(active)v.activeModels.push_back(model);
    }
    if(prefillRows>0&&allCached&&liveTotal>0)v.liveHit=liveCached/liveTotal*100;
    return v;
}
