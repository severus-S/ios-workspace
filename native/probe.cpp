#include "pipe_client.h"
#include "rime_host.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using gray::Json;
void Require(bool value,const std::string& reason){if(!value)throw std::runtime_error(reason);}
void Report(const char* name,const Json& evidence=Json::object()){std::cout<<Json{{"check",name},{"status","passed"},{"evidence",evidence}}.dump()<<std::endl;}
Json Menu(const std::vector<gray::Candidate>& values){Json result=Json::array();for(const auto& value:values)result.push_back({{"text",value.text},{"kind",value.kind},{"comment",value.comment},{"start",value.start},{"end",value.end}});return result;}
Json Response(const Json& request,const std::vector<std::string>& words,int sequence=1,const std::string& preview="",const std::string& status="ok"){
 Json result={{"version",1},{"status",status},{"sequence",sequence},{"snapshot",request["predict"]["snapshot"]},{"suggestions",Json::array()},{"preview",preview}};
 for(const auto& word:words)result["suggestions"].push_back({{"text",word}});
 return result;
}
bool Contains(gray::RimeHost& host,const std::string& word){for(const auto& value:host.Candidates())if(value.text==word)return true;return false;}
}

int wmain(int argc,wchar_t** argv){
 SetConsoleOutputCP(CP_UTF8);
 try{
  Require(argc==4,"usage: gray-rime-probe.exe PIPE DATA LOG");
  const std::filesystem::path data(argv[2]);
  gray::PipeClient client(argv[1]);gray::RimeHost host(data,std::filesystem::path(argv[3]));
  Report("native_engine",{{"librime",host.Version()}});

  host.SetInput("liushi");const auto local=host.Candidates();
  Require(local.size()>2,"fixture_dictionary_missing");
  int previews=0,complete=0;
  client.SendAsync(host.PredictRequest("讨论接口"));
  auto final=client.Wait([&](const Json& event){host.Apply(event);if(!event.value("preview",std::string{}).empty())++previews;else ++complete;});
  host.Apply(final);
  auto values=host.Candidates();
  Require(final.value("status","")=="ok" && previews>0 && complete>=2,"text_stream_missing");
  Require(values.size()>3 && values[0].text==local[0].text && values[1].text=="流式" && values[2].text=="流逝","streamed_order_failed");
  Report("streamed_text_and_local_first",{{"preview_events",previews},{"candidates",Menu(values)}});

  host.SetInput("xianyanb");auto before=Menu(host.Candidates());auto request=host.PredictRequest("");
  Require(host.Apply(Response(request,{},1,"显","partial")),"preview_missing");
  Require(host.Preview()=="显" && Menu(host.Candidates())==before,"preview_became_selectable");
  Require(host.Apply(Response(request,{"显眼包"},2)),"completed_line_missing");
  Require(host.Preview().empty() && host.Candidates()[1].text=="显眼包","completed_line_not_promoted");
  Require(host.Select(1)=="显眼包","completed_line_commit_failed");
  Report("preview_is_not_a_candidate");

  for(const auto& typed:{"xianyanbao","xianyanb","xyb","xianyb","x'y'b"}){
   host.SetInput(typed);request=host.PredictRequest("");
   Require(host.Apply(Response(request,{"显眼包"})),std::string("spelling_not_supported: ")+typed);
   Require(Contains(host,"显眼包"),"new_word_missing");
  }
  Report("full_initial_and_mixed_pinyin");

  host.SetInput("gouliguojiassyqyfhbqz");request=host.PredictRequest("",3000,false);
  host.Apply(Response(request,{"苟利国家生死以岂因祸福避趋之"}));
  Require(!Contains(host,"苟利国家生死以岂因祸福避趋之"),"strict_mode_corrected_input");
  request=host.PredictRequest("",3000,true);
  Require(host.Apply(Response(request,{"苟利国家生死以岂因祸福避趋之"})),"adjacent_correction_missing");
  Require(host.Candidates()[1].text=="苟利国家生死以岂因祸福避趋之" && host.Candidates()[1].comment=="AI 纠错","correction_label_missing");
  Report("bounded_adjacent_correction");

  host.SetInput("xianyanp");request=host.PredictRequest("");host.Apply(Response(request,{"显眼包"}));
  Require(!Contains(host,"显眼包") && host.Diagnostics().value("accepted",-1)==0,"wrong_reading_accepted");
  Report("local_reading_validation",host.Diagnostics());

  host.SetInput("llm");request=host.PredictRequest("",3000,false,false);
  host.Apply(Response(request,{"大语言模型","large language model"}));
  Require(!Contains(host,"大语言模型") && !Contains(host,"large language model"),"disabled_association_accepted");
  const auto semantic_first=host.Candidates()[0].text;
  request=host.PredictRequest("",3000,false,true);
  Require(host.Apply(Response(request,{"大语言模型","large language model"})),"semantic_response_missing");
  Require(host.Candidates()[0].text==semantic_first && host.Candidates()[1].text=="大语言模型" && host.Candidates()[1].comment=="AI 联想" && Contains(host,"large language model"),"semantic_candidates_wrong");
  Require(host.Select(1)=="大语言模型","semantic_commit_wrong");
  host.SetInput("llm");request=host.PredictRequest("",3000,false,true);
  host.InputChanged();rime_get_api()->process_key(static_cast<RimeSessionId>(std::stoull(request["predict"]["snapshot"]["session"].get<std::string>())), 'a', 0);
  host.Apply(Response(request,{"大语言模型"}));
  Require(!Contains(host,"大语言模型"),"stale_association_reused");
  Report("semantic_association_toggle_selection_and_stale_guard");

  host.SetInput("xianyan");request=host.PredictRequest("");
  host.InputChanged();rime_get_api()->process_key(static_cast<RimeSessionId>(std::stoull(request["predict"]["snapshot"]["session"].get<std::string>())), 'b', 0);
  Require(host.Apply(Response(request,{"显眼包"})) && Contains(host,"显眼包"),"compatible_inflight_result_lost");
  host.SetInput("jiekou");Require(!host.Apply(Response(request,{"显眼包"},2)),"new_composition_reused_old_response");
  Report("inflight_results_revalidated_after_typing");

  host.SetInput("liushi");request=host.PredictRequest("");before=Menu(host.Candidates());
  host.Apply(Response(request,{host.Candidates()[0].text}));Require(Menu(host.Candidates())==before,"local_first_duplicated");
  request=host.PredictRequest("");host.Apply(Response(request,{"流式"}));Require(host.Select(1)=="流式","native_candidate_commit_failed");
  Report("native_candidate_identity_and_selection");

  host.SetInput("liushi'jiekou");values=host.Candidates();size_t selected=values.size();
  for(size_t i=0;i<values.size();++i)if(values[i].text=="流式" && values[i].end<static_cast<int>(host.GetInput().size())){selected=i;break;}
  Require(selected<values.size(),"partial_native_candidate_missing");Require(host.Select(selected).empty(),"partial_commit_too_early");
  request=host.PredictRequest("前文");
  Require(request["predict"]["pending_input"]=="jiekou" && request["predict"]["composition_prefix"].get<std::string>().find("流式")!=std::string::npos,"composition_prefix_missing");
  Require(host.Space()=="流式接口","remaining_composition_lost");
  Report("confirmed_prefix_and_remaining_input");

  host.SetInput("xianyanb");request=host.PredictRequest("");host.Apply(Response(request,{"显眼包"},1,"","partial"));
  before=Menu(host.Candidates());host.Freeze();Require(!host.Apply(Response(request,{"显眼包","闲言包"},2)) && Menu(host.Candidates())==before,"selection_did_not_freeze");
  host.ChangeFocus();Require(!host.Apply(Response(request,{"显眼包"},3)),"focus_guard_failed");
  Report("selection_freeze_and_focus_guard");

  host.SetInput("liushi");request=host.PredictRequest("");const auto first=host.Candidates()[0].text;
  const auto began=std::chrono::steady_clock::now();Require(host.Space()==first,"space_failed");
  Require(!host.Apply(Response(request,{"刘氏"})),"reply_changed_committed_text");
  Report("space_remains_local",{{"microseconds",std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-began).count()}});

  host.SetInput("liushi");const auto top_local=host.Candidates();
  std::string next_local;
  for(const auto& value:top_local) if(value.text!="流式" && value.text!="流逝") { next_local=value.text; break; }
  request=host.PredictRequest("",3000,true,false,true);
  Require(host.Apply(Response(request,{},1,"流","partial")) && host.Candidates()[0].text==top_local[0].text,"cloud_first_preview_selectable");
  Require(host.Apply(Response(request,{"流式","流逝"},2)),"cloud_first_response_missing");
  values=host.Candidates();
  Require(values[0].text=="流式" && values[0].kind=="native" && values[0].native_index>=0 &&
          values[1].text=="流逝" && values[2].text==next_local,"cloud_first_native_order_wrong");
  size_t native_count=0;
  for(const auto& value:values) if(value.text=="流式") ++native_count;
  Require(native_count==1 && host.Space()=="流式","cloud_first_native_space_wrong");

  host.SetInput("rengong");request=host.PredictRequest("",3000,false,true,true);
  Require(host.Candidates()[0].text=="人工","cloud_first_fixture_local_missing");
  Require(host.Apply(Response(request,{"人工智能"})) && host.Candidates()[0].text=="人工智能" &&
          host.Candidates()[0].kind=="temporary" && host.Space()=="人工智能","cloud_first_temporary_space_wrong");

  for(const auto& status:{"error","ok","timeout"}){
    host.SetInput("liushi");before=Menu(host.Candidates());
    const bool timeout=std::string(status)=="timeout";
    request=host.PredictRequest("",timeout ? 100 : 3000,true,false,true);
    Require(host.Apply(Response(request,{"流式"},1,"","partial")) && host.Candidates()[0].text=="流式","cloud_first_partial_missing");
    if(timeout) {
      std::this_thread::sleep_for(std::chrono::milliseconds(135));
      Require(host.Expire(),"cloud_first_timeout_not_reverted");
    } else {
      const auto carried = std::string(status)=="error" ? std::vector<std::string>{"流式"} : std::vector<std::string>{};
      Require(host.Apply(Response(request,carried,2,"",status)),"cloud_first_terminal_not_reverted");
    }
    Require(Menu(host.Candidates())==before,"cloud_first_local_order_not_restored");
  }

  host.SetInput("xianyan");request=host.PredictRequest("",3000,true,false,true);
  host.InputChanged();rime_get_api()->process_key(static_cast<RimeSessionId>(std::stoull(request["predict"]["snapshot"]["session"].get<std::string>())), 'b', 0);
  Require(!host.Apply(Response(request,{"显眼包"})) && !Contains(host,"显眼包"),"cloud_first_old_input_overwrote_new");
  host.SetInput("liushi");request=host.PredictRequest("",3000,true,false,true);
  host.Apply(Response(request,{"流式"},1,"","partial"));before=Menu(host.Candidates());host.Freeze();
  Require(!host.Apply(Response(request,{},2,"","error")) && Menu(host.Candidates())==before,"cloud_first_frozen_order_reverted");
  Require(host.Select(1)==before[1]["text"].get<std::string>(),"cloud_first_second_candidate_wrong");
  Report("cloud_first_identity_space_second_fallback_and_freeze");

  host.SetLocalPool(64);
  host.SetInput("liushi");
  const auto pool=host.RankCandidates();
  Require(pool.size()>=2 && pool.size()<=64,"local_rank_pool_not_generated");
  Json order=Json::array();
  for (size_t i=pool.size();i>0;--i) order.push_back(i-1);
  Require(host.ApplyRank(pool,order),"local_rank_pool_order_rejected");
  Require(host.Candidates()[0].text==pool.back().at("text"),"local_rank_first_not_reordered");
  Require(host.Space()==pool.back().at("text"),"local_rank_space_object_mismatch");
  host.SetInput("liushi'jiekou");
  const auto partial=host.RankCandidates();
  int pick=-1;
  for (const auto& row : partial) if (row.at("text")=="流式" && row.at("end").get<int>()<static_cast<int>(host.GetInput().size())) pick=row.at("id");
  Require(pick>=0,"local_rank_partial_candidate_not_generated");
  order=Json::array({pick});
  for (const auto& row : partial) if (row.at("id")!=pick) order.push_back(row.at("id"));
  Require(host.ApplyRank(partial,order) && host.Candidates()[0].text=="流式","local_rank_partial_not_reordered");
  Require(host.Select(0).empty() && host.Space()=="流式接口","local_rank_partial_range_mapping");
  host.SetLocalPool(0);
  Report("local_rank_native_identity_and_partial_range",{{"pool",pool.size()}});

  for (int limit : {32,64,128}) {
    host.SetLocalPool(limit);
    host.SetInput("shijan");
    const auto many=host.RankCandidates();
    Require(many.size()==static_cast<size_t>(limit),"local_rank_pool_size_not_honored: "+std::to_string(many.size()));
    order=Json::array();
    for (int i=limit-1;i>=0;--i) order.push_back(i);
    Require(host.ApplyRank(many,order),"local_rank_large_pool_not_applied");
    size_t visible=0;
    do { visible+=host.Candidates().size(); } while (visible<136 && host.NextPage());
    Require(visible>=136,"unscored_tail_not_reachable");
    const auto tail=host.Candidates()[0];
    Require(tail.native_index==-1 && host.Select(0)==tail.text,"unscored_tail_commit_mismatch");
  }
  host.SetLocalPool(0);
  Report("local_rank_32_64_128_and_tail_access");

  const auto exported=data/"learning-export.txt";
  Require(host.FinishAndExportLearning(exported)>0,"learning_export_empty");
  std::ifstream file(exported,std::ios::binary);const std::string learned((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
  Require(learned.find("流式")!=std::string::npos,"native_learning_lost");
  Report("native_learning_preserved");
  return 0;
 }catch(const std::exception& error){std::cerr<<Json{{"status","failed"},{"error",error.what()}}.dump()<<std::endl;return 1;}
}
