package model

import (
	"bufio"
	"encoding/json"
	"errors"
	"io"
	"strings"

	"grayime/internal/protocol"
	"unicode/utf8"
)

// 同一请求逐片更新当前行；只有换行或正常终态才把这一行变成候选。
func streamCandidates(body io.Reader, readFragments func(io.Reader, func(string) error) error, emit func(protocol.PredictionEvent) error) error {
	var line strings.Builder
	oversized := false
	finish := func() error {
		text := strings.TrimSpace(line.String())
		line.Reset()
		if oversized {
			oversized = false
			return emit(protocol.PredictionEvent{Rejection: "candidate_line_too_long"})
		}
		if text == "" {
			return nil
		}
		if err := ValidateSuggestion(protocol.Suggestion{Text: text}, protocol.PredictInput{}); err != nil {
			return emit(protocol.PredictionEvent{Rejection: err.Error()})
		}
		return emit(protocol.PredictionEvent{Text: text, Complete: true})
	}
	err := readFragments(body, func(fragment string) error {
		for _, character := range fragment {
			if character == '\r' {
				continue
			}
			if character == '\n' {
				if err := finish(); err != nil {
					return err
				}
				continue
			}
			if !oversized {
				line.WriteRune(character)
				if utf8.RuneCountInString(line.String()) > 32 {
					oversized = true
				}
			}
		}
		if !oversized && line.Len() > 0 {
			return emit(protocol.PredictionEvent{Text: line.String()})
		}
		return nil
	})
	if err != nil {
		return err
	}
	return finish()
}

func readSSE(reader io.Reader, emit func(string) error) error {
	scanner := bufio.NewScanner(reader)
	scanner.Buffer(make([]byte, 4096), 256*1024)
	var data []string
	stopped, done, contentSize := false, false, 0
	process := func() error {
		if len(data) == 0 {
			return nil
		}
		payload := strings.Join(data, "\n")
		data = nil
		if payload == "[DONE]" {
			if !stopped {
				return errors.New("missing_finish_reason")
			}
			done = true
			return nil
		}
		var chunk struct {
			Choices []struct {
				Delta struct {
					Content string `json:"content"`
				} `json:"delta"`
				FinishReason string `json:"finish_reason"`
			} `json:"choices"`
		}
		if json.Unmarshal([]byte(payload), &chunk) != nil || len(chunk.Choices) > 1 {
			return errors.New("invalid_sse_chunk")
		}
		if len(chunk.Choices) == 0 {
			return nil
		}
		choice := chunk.Choices[0]
		if choice.Delta.Content != "" {
			contentSize += len(choice.Delta.Content)
			if contentSize > 65536 {
				return errors.New("model_output_too_large")
			}
			if err := emit(choice.Delta.Content); err != nil {
				return err
			}
		}
		if choice.FinishReason != "" {
			if choice.FinishReason != "stop" {
				return errors.New("incomplete_provider_output")
			}
			stopped = true
		}
		return nil
	}
	for scanner.Scan() {
		line := scanner.Text()
		if line == "" {
			if err := process(); err != nil {
				return err
			}
			if done {
				return nil
			}
		} else if strings.HasPrefix(line, "data:") {
			data = append(data, strings.TrimPrefix(strings.TrimPrefix(line, "data:"), " "))
		}
	}
	if err := scanner.Err(); err != nil {
		return errors.New("sse_connection_interrupted")
	}
	if err := process(); err != nil {
		return err
	}
	if !done {
		return errors.New("incomplete_sse_stream")
	}
	return nil
}
