package service

import (
	"context"
	"fmt"
	"grayime/internal/config"
	"grayime/internal/protocol"
	"net/http"
	"net/http/httptest"
	"sync/atomic"
	"testing"
	"time"
)

func TestManagedPredictionsAreSerialAndSpaced(t *testing.T) {
	var calls, active, maximum atomic.Int32
	entered := make(chan time.Time, 2)
	release := make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		count := active.Add(1)
		defer active.Add(-1)
		for old := maximum.Load(); count > old; old = maximum.Load() {
			if maximum.CompareAndSwap(old, count) {
				break
			}
		}
		entered <- time.Now()
		if calls.Add(1) == 1 {
			<-release
		}
		fmt.Fprint(w, "data: {\"choices\":[{\"delta\":{\"content\":\"流式\\n\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n")
	}))
	defer server.Close()
	store, err := config.Open(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	options := config.Defaults()
	options.RankingMode = "online"
	options.Enabled = true
	options.APIURL = server.URL
	options.Model = "fixture"
	options.RequestIntervalMS = 100
	if err := store.Save(config.Update{Options: options, KeyAction: "keep"}); err != nil {
		t.Fatal(err)
	}
	control := NewControl(store)
	done := make(chan error, 2)
	invoke := func() {
		done <- control.Predict(context.Background(), protocol.PredictInput{}, nil, func(protocol.PredictionEvent) error { return nil })
	}
	go invoke()
	first := <-entered
	go invoke()
	time.Sleep(25 * time.Millisecond)
	if calls.Load() != 1 {
		t.Error("parallel request started")
	}
	close(release)
	if err := <-done; err != nil {
		t.Fatal(err)
	}
	if err := <-done; err != nil {
		t.Fatal(err)
	}
	second := <-entered
	if maximum.Load() != 1 || second.Sub(first) < 90*time.Millisecond {
		t.Fatalf("active=%d separation=%v", maximum.Load(), second.Sub(first))
	}
}
