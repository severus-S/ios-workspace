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

func TestSemanticAssociationPromptAndOutput(t *testing.T) {
	for _, enabled := range []bool{false, true} {
		t.Run(fmt.Sprint(enabled), func(t *testing.T) {
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				var body struct {
					Messages []struct {
						Content string `json:"content"`
					} `json:"messages"`
				}
				if err := json.NewDecoder(r.Body).Decode(&body); err != nil {
					t.Error(err)
					return
				}
				prompt := body.Messages[0].Content
				if strings.Contains(prompt, "允许广泛语义联想") != enabled || strings.Contains(prompt, "严格匹配输入字母") == enabled {
					t.Error("association prompt contradicts mode")
				}
				writeDemoDelta(w, "大语言模型\nlarge language model\n", "stop")
				fmt.Fprint(w, "data: [DONE]\n\n")
			}))
			defer server.Close()
			provider, _ := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
			var words []string
			err := provider.Predict(context.Background(), protocol.PredictInput{Snapshot: protocol.Snapshot{Input: "llm"}, AllowAssociations: enabled}, nil, func(event protocol.PredictionEvent) error {
				if event.Complete {
					words = append(words, event.Text)
				}
				return nil
			})
			if err != nil || !reflect.DeepEqual(words, []string{"大语言模型", "large language model"}) {
				t.Fatal("semantic outputs lost", words, err)
			}
		})
	}
}

func TestHTTPTextCandidatesArriveIncrementally(t *testing.T) {
	previewSeen, firstSeen := make(chan struct{}), make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var body map[string]json.RawMessage
		if json.NewDecoder(r.Body).Decode(&body) != nil {
			t.Error("invalid request")
			return
		}
		if string(body["stream"]) != "true" || string(body["thinking"]) != `{"type":"disabled"}` {
			t.Error("provider parameters changed")
		}
		content := string(body["messages"])
		if !strings.Contains(content, "xianyanb") || strings.Contains(content, "focus_epoch") || strings.Contains(content, "candidate_id") || strings.Contains(content, "snapshot") {
			t.Error("model received internal metadata or lost input")
		}
		writeDemoDelta(w, "显", "")
		select {
		case <-previewSeen:
		case <-r.Context().Done():
			return
		}
		writeDemoDelta(w, "眼包\n", "")
		select {
		case <-firstSeen:
		case <-r.Context().Done():
			return
		}
		writeDemoDelta(w, "闲言包", "stop")
		fmt.Fprint(w, "data: [DONE]\n\n")
	}))
	defer server.Close()
	provider, err := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{"thinking": json.RawMessage(`{"type":"disabled"}`)}})
	if err != nil {
		t.Fatal(err)
	}
	var completed []string
	preview := false
	err = provider.Predict(context.Background(), protocol.PredictInput{Snapshot: protocol.Snapshot{Input: "xianyanb"}, Context: "这里有个"}, nil, func(event protocol.PredictionEvent) error {
		if event.Complete {
			completed = append(completed, event.Text)
			if len(completed) == 1 {
				close(firstSeen)
			}
		} else if event.Text != "" && !preview {
			preview = true
			close(previewSeen)
		}
		return nil
	})
	if err != nil || !preview || !reflect.DeepEqual(completed, []string{"显眼包", "闲言包"}) {
		t.Fatalf("completed=%v preview=%v err=%v", completed, preview, err)
	}
}

func TestBadCandidateLineDoesNotDropFollowingLines(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		writeDemoDelta(w, strings.Repeat("测", 33)+"\n流式\n", "stop")
		fmt.Fprint(w, "data: [DONE]\n\n")
	}))
	defer server.Close()
	provider, _ := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
	var completed []string
	rejected := 0
	err := provider.Predict(context.Background(), protocol.PredictInput{}, nil, func(event protocol.PredictionEvent) error {
		if event.Complete {
			completed = append(completed, event.Text)
		}
		if event.Rejection != "" {
			rejected++
		}
		return nil
	})
	if err != nil || rejected != 1 || !reflect.DeepEqual(completed, []string{"流式"}) {
		t.Fatalf("completed=%v rejected=%d err=%v", completed, rejected, err)
	}
}

func TestCaretContextIsExplicitOnlyWhenFollowingTextExists(t *testing.T) {
	for _, after := range []string{"", "随后讨论历史"} {
		t.Run(fmt.Sprintf("after_%d", len(after)), func(t *testing.T) {
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				var body struct {
					Messages []struct {
						Content string `json:"content"`
					} `json:"messages"`
				}
				if err := json.NewDecoder(r.Body).Decode(&body); err != nil {
					t.Error(err)
					return
				}
				var input map[string]any
				if len(body.Messages) != 2 || json.Unmarshal([]byte(body.Messages[1].Content), &input) != nil {
					t.Error("invalid model input")
					return
				}
				if input["前文"] != "输入框原有和粘贴的正文" {
					t.Error("field context was lost")
				}
				if after == "" {
					if _, found := input["光标后正文"]; found {
						t.Error("empty suffix was sent")
					}
					if _, found := input["光标位置"]; found {
						t.Error("unneeded cursor field")
					}
				} else if input["光标后正文"] != after || input["光标位置"] == nil {
					t.Error("cursor or following text missing")
				}
				writeDemoDelta(w, "流式\n", "stop")
				fmt.Fprint(w, "data: [DONE]\n\n")
			}))
			defer server.Close()
			provider, _ := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
			if err := provider.Predict(context.Background(), protocol.PredictInput{Context: "输入框原有和粘贴的正文", ContextAfter: after}, nil, func(protocol.PredictionEvent) error { return nil }); err != nil {
				t.Fatal(err)
			}
		})
	}
}

func TestInterruptedStreamDoesNotCommitPartialLine(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { writeDemoDelta(w, "流式\n显", "") }))
	defer server.Close()
	provider, _ := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
	var completed []string
	err := provider.Predict(context.Background(), protocol.PredictInput{}, nil, func(event protocol.PredictionEvent) error {
		if event.Complete {
			completed = append(completed, event.Text)
		}
		return nil
	})
	if err == nil || !reflect.DeepEqual(completed, []string{"流式"}) {
		t.Fatalf("completed=%v err=%v", completed, err)
	}
}

func TestInvalidTextAndReservedConfigurationAreRejected(t *testing.T) {
	for _, text := range []string{"", "带\t控制符", strings.Repeat("字", 33)} {
		if ValidateSuggestion(protocol.Suggestion{Text: text}, protocol.PredictInput{}) == nil {
			t.Fatalf("accepted %q", text)
		}
	}
	for _, name := range []string{"messages", "input", "instructions", "stream"} {
		_, err := NewHTTP(Config{Endpoint: "http://127.0.0.1:1", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{name: json.RawMessage(`[]`)}})
		if err == nil {
			t.Fatalf("accepted reserved field %s", name)
		}
	}
}

func TestPredictionUsesAndRemembersV1Route(t *testing.T) {
	for _, suffix := range []string{"/chat/completions", "/responses"} {
		t.Run(suffix, func(t *testing.T) {
			var paths []string
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				paths = append(paths, r.URL.Path)
				if r.Method != "POST" || r.Header.Get("Authorization") != "Bearer route-fixture" || r.URL.Query().Get("version") != "test" {
					t.Error("request identity changed")
				}
				if r.URL.Path == "/proxy"+suffix {
					w.WriteHeader(http.StatusNotFound)
					return
				}
				if suffix == "/responses" {
					writeDemoResponseDelta(w, "流式\n", "stop")
				} else {
					writeDemoDelta(w, "流式\n", "stop")
					fmt.Fprint(w, "data: [DONE]\n\n")
				}
			}))
			defer server.Close()
			provider, err := NewHTTPWithKey(Config{Endpoint: server.URL + "/proxy" + suffix + "?version=test", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256}, "route-fixture")
			if err != nil {
				t.Fatal(err)
			}
			for i := 0; i < 2; i++ {
				if err := provider.Predict(context.Background(), protocol.PredictInput{}, nil, func(protocol.PredictionEvent) error { return nil }); err != nil {
					t.Fatal(err)
				}
			}
			if !reflect.DeepEqual(paths, []string{"/proxy" + suffix, "/proxy/v1" + suffix, "/proxy/v1" + suffix}) {
				t.Fatalf("paths=%v", paths)
			}
		})
	}
}

func TestPredictionDoesNotRetryProviderValidationErrors(t *testing.T) {
	calls := 0
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { calls++; w.WriteHeader(http.StatusBadRequest) }))
	defer server.Close()
	provider, _ := NewHTTP(Config{Endpoint: server.URL + "/chat/completions", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256})
	err := provider.Predict(context.Background(), protocol.PredictInput{}, nil, func(protocol.PredictionEvent) error { return nil })
	if err == nil || calls != 1 {
		t.Fatalf("calls=%d err=%v", calls, err)
	}
}
