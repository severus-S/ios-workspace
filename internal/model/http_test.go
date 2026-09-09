package model

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"grayime/internal/protocol"
)

func TestHTTPPreservesInputAndProviderParameters(t *testing.T) {
	firstSeen := make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var body map[string]json.RawMessage
		if err := json.NewDecoder(r.Body).Decode(&body); err != nil {
			t.Error(err)
		}
		if string(body["stream"]) != "true" || string(body["thinking"]) != `{"type":"disabled"}` {
			t.Error("provider parameters changed")
		}
		if !strings.Contains(string(body["messages"]), "xianyanb") {
			t.Error("raw typed letters missing")
		}
		w.Header().Set("Content-Type", "text/event-stream")
		writeDemoDelta(w, `{"suggestions":[{"proposal":{"text":"显`, "")
		writeDemoDelta(w, `眼包","syllables":["xian","yan","bao"]}}`, "")
		// 在客户端收到第一条建议前不输出后续内容，验证真正的增量解码。
		select {
		case <-firstSeen:
		case <-r.Context().Done():
			return
		}
		writeDemoDelta(w, `,{"candidate_id":"c1"}]}`, "stop")
		_, _ = fmt.Fprint(w, "data: [DONE]\n\n")
		w.(http.Flusher).Flush()
	}))
	defer server.Close()
	provider, err := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{"thinking": json.RawMessage(`{"type":"disabled"}`)}})
	if err != nil {
		t.Fatal(err)
	}
	var results []protocol.Suggestion
	err = provider.Predict(context.Background(), protocol.PredictInput{Snapshot: protocol.Snapshot{Input: "xianyanb"}, Candidates: []protocol.Candidate{{ID: "c1", Text: "先验包"}}}, nil, func(suggestion protocol.Suggestion) error {
		results = append(results, suggestion)
		if len(results) == 1 {
			close(firstSeen)
		}
		return nil
	})
	if err != nil || len(results) != 2 || results[0].Proposal == nil || results[0].Proposal.Text != "显眼包" || results[1].CandidateID != "c1" {
		t.Fatalf("results=%+v err=%v", results, err)
	}
}

func TestInvalidModelIdentityAndReservedConfigurationAreRejected(t *testing.T) {
	input := protocol.PredictInput{Candidates: []protocol.Candidate{{ID: "c1", Text: "流失"}}}
	for _, prediction := range []protocol.Suggestion{
		{},
		{CandidateID: "other"},
		{CandidateID: "c1", Proposal: &protocol.Proposal{Text: "流式", Syllables: []string{"liu", "shi"}}},
		{Proposal: &protocol.Proposal{Text: "流式", Syllables: []string{"liu"}}},
	} {
		if ValidateSuggestion(prediction, input) == nil {
			t.Fatalf("accepted %+v", prediction)
		}
	}
	_, err := NewHTTP(Config{Endpoint: "http://127.0.0.1:1", Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 256, ExtraBody: map[string]json.RawMessage{"messages": json.RawMessage(`[]`)}})
	if err == nil {
		t.Fatal("configuration can replace the task instructions")
	}
}

func TestTruncatedModelResponseIsNotApplied(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/event-stream")
		writeDemoDelta(w, `{"suggestions":[{"candidate_id":"c1"},{"proposal":{"text":"显`, "length")
	}))
	defer server.Close()
	provider, err := NewHTTP(Config{Endpoint: server.URL, Model: "fixture", TimeoutMS: 1000, MaxOutputTokens: 1})
	if err != nil {
		t.Fatal(err)
	}
	var accepted []protocol.Suggestion
	err = provider.Predict(context.Background(), protocol.PredictInput{Candidates: []protocol.Candidate{{ID: "c1", Text: "流式"}}}, nil, func(suggestion protocol.Suggestion) error { accepted = append(accepted, suggestion); return nil })
	if err == nil || len(accepted) != 1 || accepted[0].CandidateID != "c1" {
		t.Fatal("truncated output was accepted")
	}
}
