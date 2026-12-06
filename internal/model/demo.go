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
			Model        string        `json:"model"`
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
				Input      string   `json:"待转换输入"`
				Context    string   `json:"前文"`
				After      string   `json:"光标后正文"`
				Candidates []string `json:"本地候选"`
			}
			if json.Unmarshal([]byte(text), &input) != nil {
				http.Error(w, "invalid fixture input", 400)
				return
			}
			var suggestions []string
			preferred, other := "流式", "刘氏"
			if strings.Contains(input.Context+input.After, "历史") {
				preferred, other = "刘氏", "流式"
			}
			for _, candidate := range input.Candidates {
				if candidate == preferred {
					suggestions = append(suggestions, candidate)
				}
			}
			raw := input.Input
			if raw == "liushi" {
				suggestions = append(suggestions, "流逝")
			}
			for _, candidate := range input.Candidates {
				if candidate == other {
					suggestions = append(suggestions, candidate)
				}
			}
			if strings.HasPrefix(raw, "xianyanb") {
				suggestions = []string{"显眼包", "闲言包"}
			}
			if raw == "liushim" {
				suggestions = []string{"流式喵"}
			}
			if raw == "jsj" {
				suggestions = []string{"计算机"}
			}
			if raw == "llm" {
				suggestions = []string{"大语言模型", "large language model"}
			}
			if raw == "rengong" {
				suggestions = []string{"人工智能"}
			}
			// 用错误读音验证宿主拒绝模型自报的错误拼音。
			if raw == "xianyanp" {
				suggestions = []string{"显眼包"}
			}
			if !body.Stream {
				http.Error(w, "fixture requires streaming prediction", 400)
				return
			}
			w.Header().Set("Content-Type", "text/event-stream")
			for _, suggestion := range suggestions {
				runes := []rune(suggestion)
				writeDelta(w, string(runes[:len(runes)/2]), "")
				fragmentDelay := time.NewTimer(20 * time.Millisecond)
				select {
				case <-r.Context().Done():
					fragmentDelay.Stop()
					return
				case <-fragmentDelay.C:
				}
				writeDelta(w, string(runes[len(runes)/2:])+"\n", "")
				if body.Model == "fixture-abort" {
					select {
					case <-r.Context().Done():
					case <-time.After(600 * time.Millisecond):
					}
					return
				}
			}
			writeDelta(w, "", "stop")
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
