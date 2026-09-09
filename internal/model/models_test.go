package model

import (
	"context"
	"net/http"
	"net/http/httptest"
	"testing"
)

func TestModelDiscoveryUsesServerIDsAndUserKey(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Method != "GET" || r.URL.Path != "/v1/models" || r.Header.Get("Authorization") != "Bearer fixture-model-key" {
			t.Error("incorrect discovery request")
		}
		_, _ = w.Write([]byte(`{"data":[{"id":"fast-model"},{"id":"vision-model"},{"id":"fast-model"}]}`))
	}))
	defer server.Close()
	models, err := ListModels(context.Background(), server.URL+"/v1/models", "fixture-model-key")
	if err != nil || len(models) != 2 || models[0] != "fast-model" || models[1] != "vision-model" {
		t.Fatalf("models=%v err=%v", models, err)
	}
}
