package scene

import (
	"testing"
	"time"

	"grayime/internal/protocol"
)

func TestSceneDeduplicationVersionsAndExpiry(t *testing.T) {
	var cache Cache
	now := time.Unix(100, 0)
	frame := protocol.Frame{Key: protocol.SceneKey{Target: "window", Epoch: 1, Config: "a"}, Image: []byte("first"), TTLMS: 1000}
	first, state, _ := cache.Begin(frame, now)
	if state != "analyze" {
		t.Fatal(state)
	}
	_, state, _ = cache.Begin(frame, now.Add(time.Millisecond))
	if state != "pending" {
		t.Fatal("duplicate in-flight image scheduled another upload")
	}
	frame.Image = []byte("second")
	second, _, _ := cache.Begin(frame, now.Add(2*time.Millisecond))
	old := protocol.Scene{Topic: "old"}
	if cache.Complete(first, &old, now) {
		t.Fatal("old result overwrote a newer frame")
	}
	current := protocol.Scene{Topic: "new", Terms: []string{"流式"}}
	if !cache.Complete(second, &current, now.Add(3*time.Millisecond)) {
		t.Fatal("current result rejected")
	}
	_, state, value := cache.Begin(frame, now.Add(4*time.Millisecond))
	if state != "cached" || value.Topic != "new" {
		t.Fatal("completed frame not reused")
	}
	value.Terms[0] = "changed outside cache"
	if cache.Lookup(frame.Key, now).Terms[0] != "流式" {
		t.Fatal("caller mutated cache")
	}
	other := frame.Key
	other.Epoch++
	if cache.Lookup(other, now) != nil {
		t.Fatal("scene leaked into another page")
	}
	other = frame.Key
	other.Config = "b"
	if cache.Lookup(other, now) != nil {
		t.Fatal("scene survived a configuration change")
	}
	if cache.Lookup(frame.Key, now.Add(2*time.Second)) != nil {
		t.Fatal("expired scene remained usable")
	}
	cache.Clear()
	if cache.Lookup(frame.Key, now) != nil {
		t.Fatal("pause did not clear scene")
	}
}

func TestSceneProposalCanCompleteTypedPrefixWithoutCreatingWord(t *testing.T) {
	input := protocol.PredictInput{Snapshot: protocol.Snapshot{Input: "xianyanb", Caret: 8}}
	scene := &protocol.Scene{Proposals: []protocol.Proposal{{Text: "显眼包", Syllables: []string{"xian", "yan", "bao"}}}}
	result := Suggestions(input, scene)
	if len(result) != 1 || result[0].Proposal == nil || result[0].Proposal.Text != "显眼包" {
		t.Fatal("prefix did not reuse the scene proposal")
	}
	input.Snapshot.Input = "xianyang"
	if len(Suggestions(input, scene)) > 0 {
		t.Fatal("unrelated pinyin matched the cached word")
	}
}
