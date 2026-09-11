package localmodel

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync/atomic"
	"testing"
)

func TestExplicitDownloadChecksumAndDefaultStatus(t *testing.T) {
	content := strings.Repeat("fixture-only", 100)
	hash := sha256.Sum256([]byte(content))
	var requests atomic.Int32
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { requests.Add(1); _, _ = w.Write([]byte(content)) }))
	defer server.Close()
	manager := &Manager{directory: t.TempDir(), spec: Spec{Name: "fixture", Filename: "test.gram", URL: server.URL, Size: int64(len(content)), SHA256: hex.EncodeToString(hash[:])}, client: server.Client()}
	if manager.Status().Installed || requests.Load() != 0 {
		t.Fatal("status lookup downloaded a model")
	}
	if err := manager.Download(context.Background(), func(Status) {}); err != nil {
		t.Fatal(err)
	}
	if !manager.Status().Installed || requests.Load() != 1 {
		t.Fatal("verified model was not recorded")
	}
	if err := manager.Download(context.Background(), func(Status) {}); err != nil || requests.Load() != 1 {
		t.Fatal("ready model was downloaded again")
	}
}
func TestFailedModelNeverBecomesInstalled(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { _, _ = w.Write([]byte("invalid")) }))
	defer server.Close()
	manager := &Manager{directory: t.TempDir(), spec: Spec{Name: "fixture", Filename: "test.gram", URL: server.URL, Size: 7, SHA256: strings.Repeat("0", 64)}, client: server.Client()}
	if manager.Download(context.Background(), func(Status) {}) == nil {
		t.Fatal("invalid checksum accepted")
	}
	if manager.Status().Installed {
		t.Fatal("invalid model marked installed")
	}
	for _, name := range []string{"test.gram", "test.gram.download"} {
		if _, err := os.Stat(filepath.Join(manager.directory, name)); !os.IsNotExist(err) {
			t.Fatal("failed download left installable data")
		}
	}
}
func TestCancelledDownloadIsRemoved(t *testing.T) {
	entered := make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(200)
		w.(http.Flusher).Flush()
		close(entered)
		<-r.Context().Done()
	}))
	defer server.Close()
	manager := &Manager{directory: t.TempDir(), spec: Spec{Name: "fixture", Filename: "test.gram", URL: server.URL, Size: 100, SHA256: strings.Repeat("0", 64)}, client: server.Client()}
	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan error, 1)
	go func() { done <- manager.Download(ctx, func(Status) {}) }()
	<-entered
	cancel()
	if <-done == nil || manager.Status().Installed {
		t.Fatal("cancelled download became installed")
	}
}

func TestUpdatedReleaseIsVerifiedAndRemainsInstalledOffline(t *testing.T) {
	content := "new official model fixture"
	hash := sha256.Sum256([]byte(content))
	var metadataRequests, fileRequests atomic.Int32
	var invalidDigest atomic.Bool
	var server *httptest.Server
	server = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path == "/release" {
			metadataRequests.Add(1)
			digest := "sha256:" + hex.EncodeToString(hash[:])
			if invalidDigest.Load() {
				digest = ""
			}
			_ = json.NewEncoder(w).Encode(map[string]any{"tag_name": "LTS", "assets": []any{map[string]any{"id": 42, "name": "test.gram", "state": "uploaded", "size": len(content), "digest": digest, "browser_download_url": server.URL + "/model"}}})
			return
		}
		fileRequests.Add(1)
		_, _ = w.Write([]byte(content))
	}))
	defer server.Close()
	spec := Spec{Name: "fixture", Filename: "test.gram", URL: server.URL + "/model", Size: 1, SHA256: strings.Repeat("0", 64), ReleaseAPI: server.URL + "/release", ReleaseTag: "LTS"}
	manager := &Manager{directory: t.TempDir(), spec: spec, client: server.Client()}
	if manager.Status().Installed || metadataRequests.Load() != 0 {
		t.Fatal("status requested release metadata")
	}
	if err := manager.Download(context.Background(), func(status Status) {
		if status.Size != int64(len(content)) {
			t.Errorf("progress used stale model size: %d", status.Size)
		}
	}); err != nil {
		t.Fatal(err)
	}
	restarted := &Manager{directory: manager.directory, spec: spec, client: server.Client()}
	if status := restarted.Status(); !status.Installed || status.Size != int64(len(content)) {
		t.Fatalf("receipt was rejected after restart: %+v", status)
	}
	if err := restarted.Download(context.Background(), func(Status) {}); err != nil || metadataRequests.Load() != 1 || fileRequests.Load() != 1 {
		t.Fatal("verified file was fetched again")
	}
	invalidDigest.Store(true)
	manager.directory = t.TempDir()
	if err := manager.Download(context.Background(), func(Status) {}); err == nil || fileRequests.Load() != 1 {
		t.Fatal("metadata without checksum allowed a download")
	}
}
