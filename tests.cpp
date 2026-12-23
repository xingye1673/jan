#include "metrics.h"
#include <cassert>
#include <iostream>
int main(){
 J s=J::parse(R"({"status":"ok","active_requests":2,"waiting_requests":1,"models_loading":0})");
 J a=J::parse(R"({"active_models":{"total_active_requests":2,"total_waiting_requests":1,"models":[{"id":"Model-A","active_requests":2,"prefilling":[{"request_id":"a","total":20000,"processed":15000,"cached_tokens":10000,"speed":2000,"eta":2.5,"elapsed":1}],"generating":[{"request_id":"b","generated_tokens":25,"tokens_per_second":120,"prompt_tokens":1000,"elapsed_seconds":4}],"waiting":[{"request_id":"q","elapsed_seconds":6}]}]}})");
 Carousel c;auto v=parse_view(s,a);c.update(v,0);assert(v.online&&v.live&&v.active==2&&v.waiting==1&&v.rows.size()==3);assert(v.rows[c.index(v)].id=="a"&&v.rows[c.index(v)].hit()==50&&v.rows[c.index(v)].eta==2.5);
 c.tick(v,3,2999);assert(v.rows[c.index(v)].id=="a");c.tick(v,3,3000);assert(v.rows[c.index(v)].id=="b");c.tick(v,0,10000);assert(v.rows[c.index(v)].id=="b");
 c.step(v,-1,10001);assert(v.rows[c.index(v)].id=="a");
 auto& m=a["active_models"]["models"][0];m["prefilling"]=J::array();m["generating"].push_back(J::parse(R"({"request_id":"a","generated_tokens":42,"tokens_per_second":36,"prompt_tokens":20000,"elapsed_seconds":1})"));
 v=parse_view(s,a);c.update(v,11000);assert(v.rows[c.index(v)].id=="a"&&v.rows[c.index(v)].phase==Phase::Decode&&v.rows[c.index(v)].hit()==50);
 a["active_models"]["models"].push_back(J::parse(R"({"id":"Model-B","active_requests":1,"prefilling":[{"request_id":"new","total":4000,"processed":500,"speed":500,"elapsed":0.2}]})"));
 v=parse_view(s,a);c.update(v,12000);assert(v.rows[c.index(v)].model=="Model-B"&&!v.rows[c.index(v)].hit()&&v.rows[c.index(v)].eta==7);
 a["active_models"]["models"].erase(1);v=parse_view(s,a);c.update(v,13000);assert(v.rows[c.index(v)].model=="Model-A");
 v=parse_view(s,J());c.update(v,14000);assert(v.limited&&v.rows.empty()&&c.selected.empty());
 v=parse_view(J::parse(R"({"status":"error"})"),a);assert(!v.online);
 assert(compact_number(12200)=="12.2K"&&compact_number(35)=="35"&&compact_number(1100000)=="1.1M");
 assert(token_pair(11800,12200)=="11.8/12.2K"&&token_pair(250,12200)=="250/12.2K");
 std::cout<<"Request parsing and carousel fixtures passed\n";
}
