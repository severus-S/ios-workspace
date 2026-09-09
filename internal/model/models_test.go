package model

import (
	"context"
	"net/http"
	"net/http/httptest"
	"reflect"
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

func TestModelDiscoveryTriesV1WithTheSameCredentials(t *testing.T) {
	for _, initial := range []string{"not_found", "unauthorized", "html", "empty"} {
		t.Run(initial, func(t *testing.T) {
			var paths []string
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				paths = append(paths, r.URL.Path)
				if r.Header.Get("Authorization") != "Bearer fixture-key" || r.URL.Query().Get("api-version") != "test" {
					t.Error("fallback lost credentials or query parameters")
				}
				if r.URL.Path == "/proxy/models" {
					switch initial {
					case "not_found":
						w.WriteHeader(http.StatusNotFound)
					case "unauthorized":
						w.WriteHeader(http.StatusUnauthorized)
					case "html":
						_, _ = w.Write([]byte("<html>gateway homepage</html>"))
					case "empty":
						_, _ = w.Write([]byte(`{"data":[]}`))
					}
					return
				}
				_, _ = w.Write([]byte(`{"data":[{"id":"available-model"}]}`))
			}))
			defer server.Close()
			models, err := ListModels(context.Background(), server.URL+"/proxy/models?api-version=test", "fixture-key")
			if err != nil || !reflect.DeepEqual(models, []string{"available-model"}) || !reflect.DeepEqual(paths, []string{"/proxy/models", "/proxy/v1/models"}) {
				t.Fatalf("paths=%v models=%v err=%v", paths, models, err)
			}
		})
	}
}

func TestModelDiscoveryPreservesCustomPathsAndAvoidsDuplicateV1(t *testing.T) {
	for _, test := range []struct {
		path string
		want []string
	}{
		{"/gateway/model", []string{"/gateway/model", "/gateway/v1/model"}},
		{"/gateway/v1/models", []string{"/gateway/v1/models"}},
		{"/custom-list", []string{"/custom-list"}},
	} {
		t.Run(test.path, func(t *testing.T) {
			var paths []string
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				paths = append(paths, r.URL.Path)
				w.WriteHeader(http.StatusNotFound)
			}))
			defer server.Close()
			_, err := ListModels(context.Background(), server.URL+test.path, "")
			if err == nil || !reflect.DeepEqual(paths, test.want) {
				t.Fatalf("paths=%v err=%v", paths, err)
			}
		})
	}
}
