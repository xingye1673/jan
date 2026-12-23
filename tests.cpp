#include "metrics.h"
#include <cassert>
#include <iostream>
int main(){
 CacheTracker c;
 J s=J::parse(R"({"status":"ok","active_requests":2,"waiting_requests":1,"models_loaded":1,"loaded_models":["Qwen4-35B"],"total_prompt_tokens":1000,"total_cached_tokens":500,"uptime_seconds":10,"avg_prefill_tps":100,"avg_generation_tps":20})");
 J a=J::parse(R"({"active_models":{"total_active_requests":2,"total_waiting_requests":1,"models":[{"id":"Qwen4-35B","active_requests":2,"prefilling":[{"total":22000,"processed":15000,"speed":2000}],"generating":[{"generated_tokens":25,"tokens_per_second":120,"prompt_tokens":1000}]}]}})");
 auto v=parse_view(s,a,c);assert(v.online&&v.live&&v.active==2&&v.waiting==1&&v.rows.size()==2&&v.prefill==2000&&v.decode==120&&v.sessionHit==50&&!v.liveHit&&!v.recentHit);
 s["total_prompt_tokens"]=1400;s["total_cached_tokens"]=800;s["uptime_seconds"]=11;v=parse_view(s,a,c);assert(v.recentHit==75&&v.recentCache==300&&v.recentPrompt==400);
 v=parse_view(s,J(),c);assert(v.limited&&!v.live&&!v.prefill&&!v.decode&&v.active==2&&v.recentHit==75);
 s["total_prompt_tokens"]=0;s["total_cached_tokens"]=0;s["uptime_seconds"]=1;v=parse_view(s,J(),c);assert(!v.recentHit&&!v.sessionHit);
 a["active_models"]["models"][0]["prefilling"][0]["cached_tokens"]=11000;v=parse_view(s,a,c);assert(v.liveHit==50);
 v=parse_view(J::parse(R"({"status":"error"})"),a,c);assert(!v.online);
 std::cout<<"Metrics fixtures passed\n";
}
