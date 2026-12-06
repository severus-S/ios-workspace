package config

import (
	"bytes"
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

func TestSettingsProtectKeyAndRoundTripAllFields(t *testing.T) {
	directory := t.TempDir()
	store, err := Open(directory)
	if err != nil {
		t.Fatal(err)
	}
	options := Defaults()
	if store.View().Options.CloudFirst {
		t.Fatal("cloud-first ordering must be opt-in")
	}
	options.CloudFirst = true
	options.Enabled, options.APIURL, options.Model = true, "http://127.0.0.1:8901/v1", "自由填写的模型"
	options.ModelsURL = "http://127.0.0.1:8901/custom/models"
	options.AllowAssociations = false
	options.ExtraBody["reasoning_effort"] = json.RawMessage(`"high"`)
	options.ExtraBody["temperature"] = json.RawMessage(`0.25`)
	const fakeKey = "fixture-only-not-a-real-api-key"
	if err := store.Save(Update{Options: options, KeyAction: "replace", APIKey: fakeKey}); err != nil {
		t.Fatal(err)
	}
	raw, err := os.ReadFile(filepath.Join(directory, "settings.json"))
	if err != nil || bytes.Contains(raw, []byte(fakeKey)) {
		t.Fatal("key was not protected")
	}
	loaded, err := Open(directory)
	if err != nil {
		t.Fatal(err)
	}
	view, key, err := loaded.Snapshot()
	if view.Options.AllowAssociations {
		t.Fatal("disabled associations did not persist")
	}
	if !view.Options.CloudFirst {
		t.Fatal("enabled cloud-first ordering did not persist")
	}
	if err != nil || key != fakeKey || !view.HasKey || view.Options.Model != options.Model || string(view.Options.ExtraBody["reasoning_effort"]) != `"high"` || view.Options.ModelsURL != options.ModelsURL {
		t.Fatalf("round trip failed: err=%v", err)
	}
	options.APIURL = "http://127.0.0.1:8902/v1"
	if loaded.Save(Update{Options: options, KeyAction: "keep"}) == nil {
		t.Fatal("saved secret silently moved to another service")
	}
	if err := loaded.Save(Update{Options: options, KeyAction: "clear"}); err != nil {
		t.Fatal(err)
	}
	if loaded.View().HasKey {
		t.Fatal("explicit key clearing did not persist")
	}
}

func TestEndpointsAcceptBaseAndCompleteURLs(t *testing.T) {
	for _, input := range []string{"https://example.invalid/proxy/v1", "https://example.invalid/proxy/v1/chat/completions/"} {
		chat, models, err := Endpoints(input, "")
		if err != nil || chat != "https://example.invalid/proxy/v1/chat/completions" || models != "https://example.invalid/proxy/v1/models" {
			t.Fatalf("incorrect endpoints: %q %q %v", chat, models, err)
		}
	}
	chat, models, err := Endpoints("https://example.invalid/v1?api-version=2026-01", "https://example.invalid/list")
	if err != nil || chat != "https://example.invalid/v1/chat/completions?api-version=2026-01" || models != "https://example.invalid/list" {
		t.Fatal("custom models URL or query was lost")
	}
}

func TestResponsesEndpointsPreservePrefixAndQuery(t *testing.T) {
	for _, address := range []string{"https://example.invalid/proxy/v1/responses?version=1", "https://example.invalid/proxy/v1/responses/?version=1"} {
		endpoint, models, err := Endpoints(address, "")
		if err != nil || endpoint != "https://example.invalid/proxy/v1/responses?version=1" || models != "https://example.invalid/proxy/v1/models?version=1" {
			t.Fatalf("%q %q %v", endpoint, models, err)
		}
	}
}
