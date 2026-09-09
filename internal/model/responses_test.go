package model

import (
	"context"
	"encoding/json"
	"fmt"
	"grayime/internal/protocol"
	"net/http"
	"net/http/httptest"
	"reflect"
	"strings"
	"testing"
)

func responseEvent(w http.ResponseWriter, kind string, fields map[string]any) {
	fields["type"] = kind
	data, _ := json.Marshal(fields)
	fmt.Fprintf(w, "event: %s\ndata: %s\n\n", kind, data)
	w.(http.Flusher).Flush()
}

func TestResponsesTextStreamAndReasoning(t *testing.T) {
	first := make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var body map[string]json.RawMessage
		if json.NewDecoder(r.Body).Decode(&body) != nil {
			t.Error("invalid request")
			return
		}
		if r.URL.Path != "/prefix/v1/responses" || r.URL.Query().Get("api-version") != "test" || r.Header.Get("Authorization") != "Bearer fixture-key" {
			t.Error("request identity changed")
		}
		if string(body["stream"]) != "true" || string(body["max_output_tokens"]) != "256" || string(body["store"]) != "false" || !strings.Contains(string(body["input"]), "xianyanb") {
			t.Error("missing response input")
		}
		if body["messages"] != nil || body["max_tokens"] != nil || body["reasoning_effort"] != nil {
			t.Error("Chat fields leaked")
		}
		var reasoning map[string]string
		json.Unmarshal(body["reasoning"], &reasoning)
		if reasoning["effort"] != "high" || reasoning["summary"] != "auto" {
			t.Error("reasoning parameters lost")
		}
		responseEvent(w, "response.reasoning_summary_text.delta", map[string]any{"delta": "ignored"})
		responseEvent(w, "response.output_text.delta", map[string]any{"delta": "显眼"})
		responseEvent(w, "response.output_text.delta", map[string]any{"delta": "包\n"})
		select {
		case <-first:
		case <-r.Context().Done():
			return
		}
		responseEvent(w, "response.output_text.delta", map[string]any{"delta": "闲言包"})
		responseEvent(w, "response.completed", map[string]any{"response": map[string]any{"status": "completed"}})
	}))
	defer server.Close()
	provider, err := NewHTTPWithKey(Config{Endpoint: server.URL + "/prefix/v1/responses?api-version=test", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{"reasoning_effort": json.RawMessage(`"high"`), "reasoning": json.RawMessage(`{"summary":"auto"}`)}}, "fixture-key")
	if err != nil {
		t.Fatal(err)
	}
	var completed []string
	err = provider.Predict(context.Background(), protocol.PredictInput{Snapshot: protocol.Snapshot{Input: "xianyanb"}}, nil, func(event protocol.PredictionEvent) error {
		if event.Complete {
			completed = append(completed, event.Text)
			if len(completed) == 1 {
				close(first)
			}
		}
		return nil
	})
	if err != nil || !reflect.DeepEqual(completed, []string{"显眼包", "闲言包"}) {
		t.Fatalf("%v %v", completed, err)
	}
}

func TestResponsesFailureKeepsOnlyCompleteLines(t *testing.T) {
	for _, terminal := range []string{"response.failed", "response.incomplete", "error", "response.refusal.delta", "disconnect"} {
		t.Run(terminal, func(t *testing.T) {
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				responseEvent(w, "response.output_text.delta", map[string]any{"delta": "流式\n显"})
				if terminal != "disconnect" {
					responseEvent(w, terminal, map[string]any{})
				}
			}))
			defer server.Close()
			provider, _ := NewHTTP(Config{Endpoint: server.URL + "/responses", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
			var completed []string
			err := provider.Predict(context.Background(), protocol.PredictInput{}, nil, func(event protocol.PredictionEvent) error {
				if event.Complete {
					completed = append(completed, event.Text)
				}
				return nil
			})
			if err == nil || !reflect.DeepEqual(completed, []string{"流式"}) {
				t.Fatalf("%v %v", completed, err)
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
	value, err := provider.Analyze(context.Background(), protocol.Frame{MIME: "image/png", Image: []byte("fixture-only")})
	if err != nil || value.Topic != "测试" {
		t.Fatalf("%+v %v", value, err)
	}
}
