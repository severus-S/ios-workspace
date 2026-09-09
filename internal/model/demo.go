package model

import (
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"time"

	"grayime/internal/protocol"
)

type demoMessage struct {
	Role    string          `json:"role"`
	Content json.RawMessage `json:"content"`
}

// StartDemo 模拟服务商的 HTTP 接口。它不理解图片，不代表真实模型能力。
func StartDemo(delay time.Duration) (*HTTP, func(), error) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		defer r.Body.Close()
		if r.Method == http.MethodGet && strings.HasSuffix(r.URL.Path, "/models") {
			w.Header().Set("Content-Type", "application/json")
			_, _ = fmt.Fprint(w, `{"data":[{"id":"fixture-fast"},{"id":"fixture-vision"}]}`)
			return
		}
		var body struct {
			Stream       bool          `json:"stream"`
			Messages     []demoMessage `json:"messages"`
			Input        []demoMessage `json:"input"`
			Instructions string        `json:"instructions"`
		}
		if json.NewDecoder(http.MaxBytesReader(w, r.Body, 6*1024*1024)).Decode(&body) != nil {
			http.Error(w, "invalid fixture request", 400)
			return
		}
		responses := strings.HasSuffix(r.URL.Path, "/responses")
		writeDelta := writeDemoDelta
		if responses {
			instructions, _ := json.Marshal(body.Instructions)
			body.Messages = append([]demoMessage{{Role: "system", Content: instructions}}, body.Input...)
			writeDelta = writeDemoResponseDelta
		}
		if len(body.Messages) != 2 {
			http.Error(w, "invalid fixture request", 400)
			return
		}
		timer := time.NewTimer(delay)
		defer timer.Stop()
		select {
		case <-r.Context().Done():
			return
		case <-timer.C:
		}
		var text string
		var output any
		if json.Unmarshal(body.Messages[1].Content, &text) == nil {
			var input struct {
				Input protocol.PredictInput `json:"input"`
				Scene *protocol.Scene       `json:"scene"`
			}
			if json.Unmarshal([]byte(text), &input) != nil {
				http.Error(w, "invalid fixture input", 400)
				return
			}
			var suggestions []protocol.Suggestion
			preferred, other := "流式", "刘氏"
			if strings.Contains(input.Input.Context, "历史") {
				preferred, other = "刘氏", "流式"
			}
			for _, candidate := range input.Input.Candidates {
				if candidate.Text == preferred {
					suggestions = append(suggestions, protocol.Suggestion{CandidateID: candidate.ID})
				}
			}
			raw := input.Input.Snapshot.Input
			if raw == "liushi" {
				suggestions = append(suggestions, protocol.Suggestion{Proposal: &protocol.Proposal{Text: "流逝", Syllables: []string{"liu", "shi"}}})
			}
			for _, candidate := range input.Input.Candidates {
				if candidate.Text == other {
					suggestions = append(suggestions, protocol.Suggestion{CandidateID: candidate.ID})
				}
			}
			if strings.HasPrefix(raw, "xianyanb") {
				suggestions = []protocol.Suggestion{
					{Proposal: &protocol.Proposal{Text: "显眼包", Syllables: []string{"xian", "yan", "bao"}}},
					{Proposal: &protocol.Proposal{Text: "闲言包", Syllables: []string{"xian", "yan", "bao"}}},
				}
			}
			if raw == "liushim" {
				suggestions = []protocol.Suggestion{{Proposal: &protocol.Proposal{Text: "流式喵", Syllables: []string{"liu", "shi", "miao"}}}}
			}
			// 用错误读音验证宿主拒绝模型自报的错误拼音。
			if raw == "xianyanp" {
				suggestions = []protocol.Suggestion{{Proposal: &protocol.Proposal{Text: "显眼包", Syllables: []string{"xian", "yan", "pao"}}}}
			}
			if !body.Stream {
				http.Error(w, "fixture requires streaming prediction", 400)
				return
			}
			w.Header().Set("Content-Type", "text/event-stream")
			writeDelta(w, `{"suggestions":[`, "")
			for i, suggestion := range suggestions {
				encoded, _ := json.Marshal(suggestion)
				runes := []rune(string(encoded))
				prefix := ""
				if i > 0 {
					prefix = ","
				}
				writeDelta(w, prefix+string(runes[:len(runes)/2]), "")
				fragmentDelay := time.NewTimer(20 * time.Millisecond)
				select {
				case <-r.Context().Done():
					fragmentDelay.Stop()
					return
				case <-fragmentDelay.C:
				}
				writeDelta(w, string(runes[len(runes)/2:]), "")
			}
			writeDelta(w, "]}", "stop")
			if !responses {
				_, _ = fmt.Fprint(w, "data: [DONE]\n\n")
			}
			w.(http.Flusher).Flush()
			return
		} else {
			output = protocol.Scene{Topic: "模拟场景：流式接口与网络用语", Terms: []string{"流式", "接口"}, Proposals: []protocol.Proposal{{Text: "显眼包", Syllables: []string{"xian", "yan", "bao"}}}}
		}
		encoded, _ := json.Marshal(output)
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(map[string]any{"choices": []any{map[string]any{"message": map[string]string{"content": string(encoded)}, "finish_reason": "stop"}}})
	}))
	provider, err := NewHTTP(Config{Endpoint: server.URL, Model: "fixture-only", TimeoutMS: 5000, MaxOutputTokens: 256})
	if err != nil {
		server.Close()
		return nil, nil, err
	}
	return provider, server.Close, nil
}

func writeDemoResponseDelta(w http.ResponseWriter, content, finish string) {
	data, _ := json.Marshal(map[string]any{"type": "response.output_text.delta", "delta": content})
	fmt.Fprintf(w, "event: response.output_text.delta\ndata: %s\n\n", data)
	if finish != "" {
		fmt.Fprint(w, "event: response.completed\ndata: {\"type\":\"response.completed\",\"response\":{\"status\":\"completed\"}}\n\n")
	}
	w.(http.Flusher).Flush()
}

func (h *HTTP) Endpoint() string { return h.config.Endpoint }

func writeDemoDelta(w http.ResponseWriter, content, finish string) {
	var reason any
	if finish != "" {
		reason = finish
	}
	encoded, _ := json.Marshal(map[string]any{"choices": []any{map[string]any{"delta": map[string]string{"content": content}, "finish_reason": reason}}})
	_, _ = fmt.Fprintf(w, "data: %s\n\n", encoded)
	w.(http.Flusher).Flush()
}
