package model

import (
	"bufio"
	"encoding/json"
	"errors"
	"io"
	"strings"
)

func (h *HTTP) responseBody(body map[string]any, messages []map[string]any) error {
	input := make([]map[string]any, 0, len(messages))
	for _, message := range messages {
		if message["role"] == "system" {
			body["instructions"] = message["content"]
			continue
		}
		content := message["content"]
		if parts, ok := content.([]map[string]any); ok {
			converted := make([]map[string]any, 0, len(parts))
			for _, part := range parts {
				switch part["type"] {
				case "text":
					converted = append(converted, map[string]any{"type": "input_text", "text": part["text"]})
				case "image_url":
					image, ok := part["image_url"].(map[string]string)
					if !ok {
						return errors.New("invalid_image_input")
					}
					converted = append(converted, map[string]any{"type": "input_image", "image_url": image["url"]})
				default:
					return errors.New("unsupported_input_part")
				}
			}
			content = converted
		}
		input = append(input, map[string]any{"role": message["role"], "content": content})
	}
	body["input"], body["max_output_tokens"] = input, h.config.MaxOutputTokens
	// 每次预测已经携带完整快照，不建立服务端对话链。
	if _, specified := body["store"]; !specified {
		body["store"] = false
	}
	reasoning := make(map[string]json.RawMessage)
	if raw, ok := h.config.ExtraBody["reasoning"]; ok {
		if json.Unmarshal(raw, &reasoning) != nil || reasoning == nil {
			return errors.New("invalid_reasoning_parameter")
		}
	}
	if effort, ok := h.config.ExtraBody["reasoning_effort"]; ok {
		reasoning["effort"] = effort
		delete(body, "reasoning_effort")
	}
	if raw, ok := h.config.ExtraBody["thinking"]; ok {
		var thinking struct {
			Type string `json:"type"`
		}
		if json.Unmarshal(raw, &thinking) == nil && thinking.Type == "disabled" {
			reasoning["effort"] = json.RawMessage(`"none"`)
			delete(body, "thinking")
		}
	}
	if len(reasoning) > 0 {
		body["reasoning"] = reasoning
	}
	return nil
}

func responseText(data []byte) (string, error) {
	var response struct {
		Status string `json:"status"`
		Output []struct {
			Type    string `json:"type"`
			Content []struct {
				Type string `json:"type"`
				Text string `json:"text"`
			} `json:"content"`
		} `json:"output"`
	}
	if json.Unmarshal(data, &response) != nil {
		return "", errors.New("invalid_provider_body")
	}
	if response.Status != "completed" {
		return "", errors.New("incomplete_provider_output")
	}
	var text strings.Builder
	for _, item := range response.Output {
		if item.Type != "message" {
			continue
		}
		for _, part := range item.Content {
			if part.Type == "refusal" {
				return "", errors.New("provider_refusal")
			}
			if part.Type == "output_text" {
				text.WriteString(part.Text)
			}
		}
	}
	if text.Len() == 0 {
		return "", errors.New("missing_provider_text")
	}
	return text.String(), nil
}

func readResponsesSSE(reader io.Reader, emit func(string) error) error {
	scanner := bufio.NewScanner(reader)
	scanner.Buffer(make([]byte, 4096), 256*1024)
	var data []string
	eventSize, contentSize := 0, 0
	completed := false
	process := func() error {
		if len(data) == 0 {
			return nil
		}
		payload := strings.Join(data, "\n")
		data = nil
		eventSize = 0
		var event struct {
			Type     string `json:"type"`
			Delta    string `json:"delta"`
			Response struct {
				Status string `json:"status"`
			} `json:"response"`
		}
		if json.Unmarshal([]byte(payload), &event) != nil || event.Type == "" {
			return errors.New("invalid_responses_event")
		}
		switch event.Type {
		case "response.output_text.delta":
			contentSize += len(event.Delta)
			if contentSize > 65536 {
				return errors.New("model_output_too_large")
			}
			return emit(event.Delta)
		case "response.completed":
			if event.Response.Status != "completed" {
				return errors.New("incomplete_provider_output")
			}
			completed = true
		case "error", "response.failed":
			return errors.New("provider_stream_failed")
		case "response.incomplete":
			return errors.New("incomplete_provider_output")
		case "response.refusal.delta", "response.refusal.done":
			return errors.New("provider_refusal")
		}
		return nil
	}
	for scanner.Scan() {
		line := scanner.Text()
		if line == "" {
			if err := process(); err != nil {
				return err
			}
			if completed {
				return nil
			}
		} else if strings.HasPrefix(line, "data:") {
			eventSize += len(line)
			if eventSize > 256*1024 {
				return errors.New("responses_event_too_large")
			}
			data = append(data, strings.TrimPrefix(strings.TrimPrefix(line, "data:"), " "))
		}
	}
	if scanner.Err() != nil {
		return errors.New("sse_connection_interrupted")
	}
	if err := process(); err != nil {
		return err
	}
	if !completed {
		return errors.New("incomplete_sse_stream")
	}
	return nil
}
