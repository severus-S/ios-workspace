package model

import (
	"context"
	"encoding/json"
	"fmt"
	"grayime/internal/protocol"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

func responseEvent(w http.ResponseWriter, kind string, fields map[string]any) {
	fields["type"] = kind
	data, _ := json.Marshal(fields)
	fmt.Fprintf(w, "event: %s\ndata: %s\n\n", kind, data)
	w.(http.Flusher).Flush()
}

func TestResponsesRequestAndIncrementalSuggestions(t *testing.T) {
	first := make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var body map[string]json.RawMessage
		if json.NewDecoder(r.Body).Decode(&body) != nil {
			t.Error("invalid request")
			return
		}
		if r.URL.Path != "/prefix/v1/responses" || r.URL.Query().Get("api-version") != "test" || r.Header.Get("Authorization") != "Bearer fixture-key" {
			t.Error("endpoint or credentials changed")
		}
		if string(body["stream"]) != "true" || string(body["max_output_tokens"]) != "256" || string(body["store"]) != "false" || len(body["instructions"]) == 0 || !strings.Contains(string(body["input"]), "xianyanb") {
			t.Error("missing Responses request fields")
		}
		if body["messages"] != nil || body["max_tokens"] != nil || body["reasoning_effort"] != nil {
			t.Error("Chat fields leaked into Responses")
		}
		var reasoning map[string]string
		json.Unmarshal(body["reasoning"], &reasoning)
		if reasoning["effort"] != "high" || reasoning["summary"] != "auto" {
			t.Error("reasoning parameters lost")
		}
		responseEvent(w, "response.reasoning_summary_text.delta", map[string]any{"delta": "ignored"})
		responseEvent(w, "response.output_text.delta", map[string]any{"delta": `{"suggestions":[{"proposal":{"text":"显`})
		responseEvent(w, "response.output_text.delta", map[string]any{"delta": `眼包","syllables":["xian","yan","bao"]}}`})
		// 第二条只在首条已被用户侧收到后发送，防止实现退化为等待整段响应。
		select {
		case <-first:
		case <-r.Context().Done():
			return
		}
		responseEvent(w, "response.output_text.delta", map[string]any{"delta": `,{"candidate_id":"c1"}]}`})
		responseEvent(w, "response.completed", map[string]any{"response": map[string]any{"status": "completed"}})
	}))
	defer server.Close()
	provider, err := NewHTTPWithKey(Config{Endpoint: server.URL + "/prefix/v1/responses?api-version=test", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{"reasoning_effort": json.RawMessage(`"high"`), "reasoning": json.RawMessage(`{"summary":"auto"}`)}}, "fixture-key")
	if err != nil {
		t.Fatal(err)
	}
	var accepted []protocol.Suggestion
	err = provider.Predict(context.Background(), protocol.PredictInput{Snapshot: protocol.Snapshot{Input: "xianyanb"}, Candidates: []protocol.Candidate{{ID: "c1", Text: "先验包"}}}, nil, func(s protocol.Suggestion) error {
		accepted = append(accepted, s)
		if len(accepted) == 1 {
			close(first)
		}
		return nil
	})
	if err != nil || len(accepted) != 2 || accepted[0].Proposal.Text != "显眼包" || accepted[1].CandidateID != "c1" {
		t.Fatalf("%+v %v", accepted, err)
	}
}

func TestResponsesFailureKeepsOnlyCompleteSuggestions(t *testing.T) {
	for _, terminal := range []string{"response.failed", "response.incomplete", "error", "response.refusal.delta", "disconnect"} {
		t.Run(terminal, func(t *testing.T) {
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				responseEvent(w, "response.output_text.delta", map[string]any{"delta": `{"suggestions":[{"candidate_id":"c1"},{"proposal":{"text":"显`})
				if terminal != "disconnect" {
					responseEvent(w, terminal, map[string]any{})
				}
			}))
			defer server.Close()
			provider, _ := NewHTTP(Config{Endpoint: server.URL + "/responses", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
			var accepted []protocol.Suggestion
			err := provider.Predict(context.Background(), protocol.PredictInput{Candidates: []protocol.Candidate{{ID: "c1", Text: "流式"}}}, nil, func(s protocol.Suggestion) error { accepted = append(accepted, s); return nil })
			if err == nil || len(accepted) != 1 || accepted[0].CandidateID != "c1" {
				t.Fatalf("%+v %v", accepted, err)
			}
		})
	}
}

func TestResponsesImageRequestAndNonStreamText(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var body map[string]json.RawMessage
		json.NewDecoder(r.Body).Decode(&body)
		if string(body["stream"]) != "false" || !strings.Contains(string(body["input"]), `"input_image"`) || !strings.Contains(string(body["input"]), "data:image/png;base64,") || string(body["reasoning"]) != `{"effort":"none"}` || body["thinking"] != nil {
			t.Error("image or reasoning conversion failed")
		}
		json.NewEncoder(w).Encode(map[string]any{"status": "completed", "output": []any{map[string]any{"type": "reasoning"}, map[string]any{"type": "message", "content": []any{map[string]string{"type": "output_text", "text": `{"topic":"测试","terms":[],"proposals":[]}`}}}}})
	}))
	defer server.Close()
	provider, _ := NewHTTP(Config{Endpoint: server.URL + "/responses", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{"thinking": json.RawMessage(`{"type":"disabled"}`)}})
	scene, err := provider.Analyze(context.Background(), protocol.Frame{MIME: "image/png", Image: []byte("fixture-only")})
	if err != nil || scene.Topic != "测试" {
		t.Fatalf("%+v %v", scene, err)
	}
}
