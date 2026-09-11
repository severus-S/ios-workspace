package settingsarchive

import (
	"bytes"
	"encoding/json"
	"os"
	"path/filepath"
	"testing"

	"grayime/internal/appearance"
	"grayime/internal/config"
)

func fixture(t *testing.T) (*config.Store, *appearance.Manager) {
	t.Helper()
	directory, shared := t.TempDir(), t.TempDir()
	for path, data := range map[string]string{
		filepath.Join(shared, "default.yaml"):           "menu: {page_size: 5}\n",
		filepath.Join(shared, "weasel.yaml"):            "style: {font_point: 14, color_scheme: dark, layout: {corner_radius: 0}}\npreset_color_schemes:\n  dark: {name: 深色, back_color: 16777215}\n",
		filepath.Join(directory, "default.custom.yaml"): "# 保留方案\npatch:\n  schema_list: [{schema: rime_ice}]\n",
		filepath.Join(directory, "weasel.custom.yaml"):  "patch:\n  app_options/demo: {ascii_mode: true}\n  style/font_point: 19\n",
	} {
		if err := os.WriteFile(path, []byte(data), 0600); err != nil {
			t.Fatal(err)
		}
	}
	store, err := config.Open(directory)
	if err != nil {
		t.Fatal(err)
	}
	options := config.Defaults()
	options.APIURL = "https://original.invalid/v1"
	options.Model = "fixture"
	options.AllowAssociations = false
	if err = store.Save(config.Update{Options: options, KeyAction: "replace", APIKey: "fixture-only-key"}); err != nil {
		t.Fatal(err)
	}
	return store, appearance.New(directory, shared)
}

func TestArchiveRoundTripAndKeyPolicy(t *testing.T) {
	store, look := fixture(t)
	document, err := Export(store, look, false)
	if err != nil {
		t.Fatal(err)
	}
	raw, _ := json.Marshal(document)
	if document.APIKey != nil || bytes.Contains(raw, []byte("fixture-only-key")) || bytes.Contains(raw, []byte("protected_key")) {
		t.Fatal("default export contains credential")
	}
	keyed, err := Export(store, look, true)
	if err != nil || keyed.APIKey == nil || *keyed.APIKey != "fixture-only-key" {
		t.Fatal("explicit key export failed", err)
	}
	document.Options.Model = "imported"
	document.Options.AllowAssociations = true
	document.Appearance.Options.ColorScheme = "personal"
	document.Appearance.Options.ColorSchemeDark = "personal"
	document.Appearance.Schemes["personal"] = json.RawMessage(`{"name":"个人配色","back_color":4278190080}`)
	document.Appearance.Style = json.RawMessage(`{"font_point":25,"layout":{"corner_radius":0,"border_width":2}}`)
	document.Appearance.Options.FontPoint = 25
	document.Appearance.Options.PageSize = 8
	imported, err := Import(store, look, document)
	if err != nil {
		t.Fatal(err)
	}
	if imported.Options != document.Appearance.Options || !store.View().Options.AllowAssociations || store.View().Options.Model != "imported" {
		t.Fatal("imported settings differ")
	}
	key, _ := store.Key()
	if key != "fixture-only-key" {
		t.Fatal("same-service import lost key")
	}
	again, err := Export(store, look, false)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Contains(again.Appearance.Schemes["personal"], []byte("4278190080")) || !bytes.Contains(again.Appearance.Style, []byte("border_width")) {
		t.Fatal("custom theme or layout lost")
	}
	for name, needle := range map[string]string{"default.custom.yaml": "schema_list", "weasel.custom.yaml": "app_options/demo"} {
		data, _ := os.ReadFile(filepath.Join(store.Directory(), name))
		if !bytes.Contains(data, []byte(needle)) {
			t.Fatal("unrelated setting lost")
		}
	}
	document.Options.APIURL = "https://new.invalid/v1"
	if _, err = Import(store, look, document); err != nil || store.View().HasKey {
		t.Fatal("original key crossed services", err)
	}
	if _, err = Import(store, look, keyed); err != nil {
		t.Fatal(err)
	}
	key, _ = store.Key()
	if key != "fixture-only-key" {
		t.Fatal("explicit imported key missing")
	}
}

func TestArchiveFailureRestoresAllAppearanceFiles(t *testing.T) {
	store, look := fixture(t)
	document, err := Export(store, look, false)
	if err != nil {
		t.Fatal(err)
	}
	before := map[string][]byte{}
	for _, name := range []string{"default.custom.yaml", "weasel.custom.yaml"} {
		before[name], err = os.ReadFile(filepath.Join(store.Directory(), name))
		if err != nil {
			t.Fatal(err)
		}
	}
	document.Appearance.Options.PageSize = 9
	originalRevision := store.View().Revision
	// 用同名目录阻止配置文件提交，验证外观已经写入后仍能恢复。
	settings := filepath.Join(store.Directory(), "settings.json")
	if err = os.Remove(settings); err != nil {
		t.Fatal(err)
	}
	if err = os.Mkdir(settings, 0700); err != nil {
		t.Fatal(err)
	}
	if _, err = Import(store, look, document); err == nil {
		t.Fatal("failed settings write accepted")
	}
	for name, original := range before {
		after, _ := os.ReadFile(filepath.Join(store.Directory(), name))
		if !bytes.Equal(original, after) {
			t.Fatal("appearance not restored", name)
		}
	}
	if store.View().Revision != originalRevision {
		t.Fatal("failed import changed active options")
	}
	document.Appearance.Schemes["bad/key"] = json.RawMessage(`{}`)
	if _, err = Import(store, look, document); err == nil {
		t.Fatal("invalid theme accepted")
	}
	for name, original := range before {
		after, _ := os.ReadFile(filepath.Join(store.Directory(), name))
		if !bytes.Equal(original, after) {
			t.Fatal("invalid archive changed files", name)
		}
	}
}
