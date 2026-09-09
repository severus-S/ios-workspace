package service

import (
	"context"
	"net"
	"sync"
	"testing"
	"time"

	"grayime/internal/protocol"
)

type controlledProvider struct {
	started            chan string
	release            <-chan struct{}
	ignoreCancellation bool
}

func (p *controlledProvider) Predict(ctx context.Context, input protocol.PredictInput, _ *protocol.Scene, emit func(protocol.PredictionEvent) error) error {
	p.started <- input.Snapshot.ID
	if input.Snapshot.ID == "first" {
		if p.ignoreCancellation {
			<-p.release
		} else {
			<-ctx.Done()
			return ctx.Err()
		}
	}
	return emit(protocol.PredictionEvent{Text: "流式", Complete: true})
}

func (*controlledProvider) Analyze(context.Context, protocol.Frame) (protocol.Scene, error) {
	return protocol.Scene{}, nil
}

func request(id string) protocol.Request {
	return protocol.Request{Version: 1, ID: id, Kind: "predict", DeadlineUnixMS: time.Now().Add(3 * time.Second).UnixMilli(), Predict: &protocol.PredictInput{
		Snapshot:   protocol.Snapshot{ID: id, Session: "same-input-session", Input: "liushi", Caret: 6, Schema: "fixture", FocusEpoch: 1, CompositionVersion: 1, CandidateVersion: 1, Scene: protocol.SceneKey{Target: "window", Epoch: 1, Config: "a"}},
		Candidates: []protocol.Candidate{{ID: "c1", Text: "流式", Start: 0, End: 6}},
	}}
}

func startSession(t *testing.T, provider *controlledProvider) net.Conn {
	t.Helper()
	server, client := net.Pipe()
	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan struct{})
	go func() { defer close(done); _ = New(provider).Serve(ctx, server) }()
	t.Cleanup(func() {
		cancel()
		_ = client.Close()
		select {
		case <-done:
		case <-time.After(3 * time.Second):
			t.Error("session did not stop")
		}
	})
	_ = client.SetDeadline(time.Now().Add(3 * time.Second))
	return client
}

func readResponse(t *testing.T, client net.Conn) protocol.Response {
	t.Helper()
	for {
		var response protocol.Response
		if err := protocol.Read(client, &response); err != nil {
			t.Fatal(err)
		}
		if response.Status != "partial" {
			return response
		}
	}
}

func TestNewInputCancelsOldTaskEvenWhenProviderReturnsLate(t *testing.T) {
	release := make(chan struct{})
	var once sync.Once
	finish := func() { once.Do(func() { close(release) }) }
	defer finish()
	provider := &controlledProvider{started: make(chan string, 2), release: release, ignoreCancellation: true}
	client := startSession(t, provider)
	if err := protocol.Write(client, request("first")); err != nil {
		t.Fatal(err)
	}
	<-provider.started
	if err := protocol.Write(client, request("second")); err != nil {
		t.Fatal(err)
	}
	second := readResponse(t, client)
	if second.ID != "second" || second.Status != "ok" {
		t.Fatalf("new input blocked: %+v", second)
	}
	finish()
	first := readResponse(t, client)
	if first.ID != "first" || first.Status != "discarded" || len(first.Suggestions) != 0 {
		t.Fatalf("late result escaped: %+v", first)
	}
}

func TestExplicitCancellationCanBeReadWhileModelIsWaiting(t *testing.T) {
	provider := &controlledProvider{started: make(chan string, 1)}
	client := startSession(t, provider)
	if err := protocol.Write(client, request("first")); err != nil {
		t.Fatal(err)
	}
	<-provider.started
	if err := protocol.Write(client, protocol.Request{Version: 1, ID: "cancel", Kind: "cancel", CancelID: "first"}); err != nil {
		t.Fatal(err)
	}
	statuses := make(map[string]string)
	for range 2 {
		response := readResponse(t, client)
		statuses[response.ID] = response.Status
	}
	if statuses["cancel"] != "ok" || statuses["first"] != "discarded" {
		t.Fatal(statuses)
	}
}

func TestExpiredRequestDoesNotCallProvider(t *testing.T) {
	provider := &controlledProvider{started: make(chan string, 1)}
	client := startSession(t, provider)
	expired := request("expired")
	expired.DeadlineUnixMS = time.Now().Add(-time.Second).UnixMilli()
	if err := protocol.Write(client, expired); err != nil {
		t.Fatal(err)
	}
	response := readResponse(t, client)
	if response.Status != "error" || response.Error != "expired" {
		t.Fatal(response)
	}
	select {
	case <-provider.started:
		t.Fatal("expired request reached provider")
	default:
	}
}
