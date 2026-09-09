package model

import (
	"bufio"
	"context"
	"encoding/json"
	"errors"
	"io"
	"strings"

	"grayime/internal/protocol"
)

// SSE 增量通过管道交给 JSON 解码器；一个对象完整时立即回调，不等待整个数组。
func streamSuggestions(body io.Reader, cancel context.CancelFunc, readFragments func(io.Reader, func(string) error) error, emit func(protocol.Suggestion) error) error {
	reader, writer := io.Pipe()
	decoded := make(chan error, 1)
	go func() {
		err := decodeSuggestions(reader, emit)
		_ = reader.CloseWithError(err)
		if err != nil {
			cancel()
		}
		decoded <- err
	}()
	err := readFragments(body, func(fragment string) error { _, err := io.WriteString(writer, fragment); return err })
	_ = writer.CloseWithError(err)
	decodeErr := <-decoded
	if decodeErr != nil {
		return decodeErr
	}
	return err
}

func decodeSuggestions(reader io.Reader, emit func(protocol.Suggestion) error) error {
	decoder := json.NewDecoder(io.LimitReader(reader, 65537))
	decoder.DisallowUnknownFields()
	expect := func(want any) bool { token, err := decoder.Token(); return err == nil && token == want }
	if !expect(json.Delim('{')) || !expect("suggestions") || !expect(json.Delim('[')) {
		return errors.New("invalid_suggestions_json")
	}
	count := 0
	for decoder.More() {
		count++
		if count > protocol.MaxSuggestions {
			return errors.New("too_many_suggestions")
		}
		var suggestion protocol.Suggestion
		if decoder.Decode(&suggestion) != nil {
			return errors.New("incomplete_suggestion")
		}
		if err := emit(suggestion); err != nil {
			return err
		}
	}
	if !expect(json.Delim(']')) || !expect(json.Delim('}')) {
		return errors.New("incomplete_suggestions_json")
	}
	var trailing any
	if decoder.Decode(&trailing) != io.EOF {
		return errors.New("trailing_model_output")
	}
	return nil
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
