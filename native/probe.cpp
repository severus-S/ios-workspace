#include "pipe_client.h"
#include "rime_host.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using gray::Json;
void Require(bool condition, const std::string& reason) { if (!condition) throw std::runtime_error(reason); }
void Report(const std::string& name, const Json& evidence = Json::object()) {
  std::cout << Json{{"check", name}, {"status", "passed"}, {"evidence", evidence}}.dump() << std::endl;
}
int64_t NowMS() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
Json Menu(const std::vector<gray::Candidate>& candidates) {
  auto result = Json::array();
  for (const auto& candidate : candidates) result.push_back({{"text", candidate.text}, {"start", candidate.start}, {"end", candidate.end}, {"kind", candidate.kind}});
  return result;
}
}

int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  try {
    Require(argc == 4, "usage: gray-rime-probe.exe PIPE DATA_DIR LOG_DIR");
    gray::PipeClient client(argv[1]);
    const std::filesystem::path data(argv[2]), logs(argv[3]);
    gray::RimeHost host(data, logs);
    Report("native_engine", {{"librime", host.Version()}});

    host.SetInput("liushi");
    const auto initial = host.Candidates();
    Require(initial.size() >= 3, "fixture_dictionary_missing");
    Json streamStages = Json::array();
    client.SendAsync(host.PredictRequest("讨论接口返回内容"));
    const auto streamed = client.Wait([&](const Json& partial) {
      Require(host.Apply(partial), "streamed_suggestion_not_applied");
      streamStages.push_back({{"sequence", partial.at("sequence")}, {"menu", Menu(host.Candidates())}});
    });
    Require(streamed.value("status", "") == "ok" && streamStages.size() == 3, "stream_did_not_deliver_each_complete_suggestion");
    host.Apply(streamed);
    const auto technical = host.Candidates();
    Require(technical[0].text == initial[0].text && technical[1].text == "流式", "second_slot_order_incorrect");
    Report("async_refresh_without_key", {{"before", Menu(initial)}, {"after", Menu(technical)}});
    Require(technical.size() >= 4 && technical[2].text == "流逝" && technical[3].text == "刘氏", "mixed_new_existing_order_incorrect");
    Report("streaming_mixes_new_and_existing_candidates", {{"stages", streamStages}});

    client.SendAsync(host.PredictRequest("改为讨论历史家族"));
    Require(host.Apply(client.Wait()) && host.Candidates()[1].text == "刘氏", "repeated_prediction_lost_original_identity");
    Report("repeated_prediction_preserves_original_identity");

    host.SetInput("liushi");
    client.SendAsync(host.PredictRequest("讨论历史中的家族"));
    Require(host.Apply(client.Wait()), "history_prediction_not_applied");
    Require(host.Candidates()[1].text == "刘氏", "context_did_not_change_prediction");
    Report("same_letters_different_context");

    host.SetInput("liushi");
    const auto duplicateBefore = host.Candidates();
    const auto duplicateRequest = host.PredictRequest("");
    const Json duplicate = {{"version", 1}, {"status", "ok"}, {"sequence", 1}, {"snapshot", duplicateRequest["predict"]["snapshot"]},
      {"suggestions", Json::array({{{"candidate_id", "c0"}}})}};
    Require(!host.Apply(duplicate) && Menu(host.Candidates()) == Menu(duplicateBefore), "first_candidate_was_duplicated");
    Report("prediction_equal_to_first_is_not_duplicated");

    host.SetInput("liushi");
    client.SendAsync(host.PredictRequest("讨论流式接口"));
    Require(host.Apply(client.Wait()), "native_learning_setup_failed");
    Require(host.Select(1) == "流式", "native_existing_commit_failed");
    Report("native_existing_selection");

    host.SetInput("liushi'jiekou");
    const auto partialBefore = Menu(host.Candidates());
    client.SendAsync(host.PredictRequest("讨论接口"));
    const auto partialResponse = client.Wait();
    Require(host.Apply(partialResponse), "partial_candidate_prediction_failed: " + partialBefore.dump() + " response=" + partialResponse.dump());
    Require(host.Select(1).empty(), "partial_selection_committed_too_early");
    const auto remaining = host.Candidates();
    Require(!remaining.empty() && remaining[0].text == "接口" && remaining[0].start > 0, "remaining_pinyin_lost");
    Require(host.Space() == "流式接口", "partial_composition_commit_failed");
    Report("partial_selection_preserves_remaining_pinyin");

    for (const auto& input : {"xianyanbao", "xianyanb"}) {
      host.SetInput(input);
      const auto before = host.Candidates();
      for (const auto& candidate : before) Require(candidate.text != "显眼包", "new_word_already_in_local_dictionary");
      client.SendAsync(host.PredictRequest("用网络用语描述引人注意的人"));
      Require(host.Apply(client.Wait()), "new_word_not_inserted");
      const auto after = host.Candidates();
      Require(after.size() > 1 && after[1].text == "显眼包" && after[1].kind == "temporary", "new_word_identity_missing");
      Require(host.Select(1) == "显眼包", "native_new_word_commit_failed");
      Report(std::string(input) == "xianyanbao" ? "missing_word_recall" : "unfinished_pinyin_completion", {{"input", input}, {"before", Menu(before)}, {"after", Menu(after)}});
    }

    host.SetInput("xianyanp");
    client.SendAsync(host.PredictRequest("模拟模型返回错误读音"));
    Require(!host.Apply(client.Wait()), "wrong_pronunciation_was_accepted");
    for (const auto& candidate : host.Candidates()) Require(candidate.text != "显眼包", "invalid_word_reached_menu");
    Report("independent_pronunciation_validation");

    host.SetInput("liushi");
    client.SendAsync(host.PredictRequest("讨论接口"));
    host.SetInput("jiekou");
    Require(!host.Apply(client.Wait()), "stale_response_applied");
    Report("edited_input_discards_old_response");

    host.SetInput("liushi");
    client.SendAsync(host.PredictRequest("讨论接口"));
    host.Freeze();
    Require(!host.Apply(client.Wait()), "navigation_freeze_failed");
    Report("navigation_freezes_candidates");

    host.SetInput("xianyanb");
    client.SendAsync(host.PredictRequest("流式输出期间开始选择"));
    Json frozenMenu;
    int updates = 0;
    client.Wait([&](const Json& partial) {
      if (++updates == 1) {
        Require(host.Apply(partial), "first_streamed_word_missing");
        frozenMenu = Menu(host.Candidates());
        host.Freeze();
      } else {
        Require(!host.Apply(partial) && Menu(host.Candidates()) == frozenMenu, "stream_changed_frozen_candidates");
      }
    });
    Require(updates == 2, "stream_fixture_did_not_continue_after_freeze");
    Report("freeze_during_stream_preserves_visible_list");

    host.SetInput("xianyanb");
    client.SendAsync(host.PredictRequest("第一条建议出现后立即选词"));
    updates = 0;
    client.Wait([&](const Json& partial) {
      if (++updates == 1) {
        Require(host.Apply(partial) && host.Select(1) == "显眼包", "early_stream_selection_failed");
      } else { Require(!host.Apply(partial), "stream_updated_after_commit"); }
    });
    Require(updates == 2, "stream_fixture_did_not_continue_after_commit");
    Report("selection_before_stream_finishes");

    host.SetInput("liushi");
    client.SendAsync(host.PredictRequest("讨论接口"));
    host.ChangeFocus();
    Require(!host.Apply(client.Wait()), "focus_epoch_guard_failed");
    Report("focus_change_discards_old_response");

    host.SetInput("liushi");
    const auto localFirst = host.Candidates()[0].text;
    client.SendAsync(host.PredictRequest("讨论接口"));
    const auto started = std::chrono::steady_clock::now();
    Require(host.Space() == localFirst, "space_did_not_commit_local_first");
    const auto commitUS = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-started).count();
    Require(!host.Apply(client.Wait()), "response_modified_committed_text");
    Report("space_does_not_wait_for_model", {{"native_commit_us", commitUS}});

    // 合成的单像素图片只用于验证带图协议，模拟服务不会理解图片。
    Json frame = {{"version", 1}, {"id", "scene-1"}, {"kind", "scene"}, {"deadline_unix_ms", NowMS()+3000},
      {"frame", {{"key", {{"target", "probe-window"}, {"epoch", 2}, {"config", "fixture-v1"}}}, {"mime", "image/png"},
        {"image", "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jOZkAAAAASUVORK5CYII="}, {"ttl_ms", 10000}}}};
    client.SendAsync(frame);
    const auto scene = client.Wait();
    Require(scene.value("status", "") == "ok" && scene.contains("scene"), "image_protocol_failed: "+scene.dump());
    frame["id"] = "scene-2";
    frame["deadline_unix_ms"] = NowMS()+3000;
    client.SendAsync(frame);
    Require(client.Wait().value("cached", false), "identical_frame_not_reused");
    host.SetInput("xianyanb");
    client.SendAsync(host.PredictRequest(""));
    const auto cached = client.Wait();
    Require(cached.value("cached", false) && host.Apply(cached), "scene_prediction_not_reused");
    Report("image_protocol_and_scene_cache", {{"real_capture", false}, {"real_model", false}});

    host.SetInput("jiekou");
    const auto disconnectedFirst = host.Candidates()[0].text;
    client.Disconnect();
    client.SendAsync(host.PredictRequest("辅助进程已失联"));
    Require(host.Space() == disconnectedFirst, "local_input_failed_without_helper");
    const auto disconnected = client.Wait();
    Require(disconnected.value("status", "") == "transport_error" && !host.Apply(disconnected), "helper_failure_was_not_isolated");
    Report("helper_disconnect_preserves_local_input");

    const auto exported = data / "learning-export.txt";
    Require(host.FinishAndExportLearning(exported) > 0, "native_learning_export_empty");
    std::ifstream file(exported, std::ios::binary);
    const std::string learned((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Require(learned.find("流式") != std::string::npos, "original_candidate_learning_lost");
    Require(learned.find("显眼包") == std::string::npos, "temporary_word_unexpectedly_persisted_to_rime");
    Report("native_learning_preserved", {{"temporary_word_learning", "not_implemented"}});
    return 0;
  } catch (const std::exception& error) {
    std::cerr << Json{{"status", "failed"}, {"error", error.what()}}.dump() << std::endl;
    return 1;
  }
}
