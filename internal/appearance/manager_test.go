package appearance

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestSavePreservesCustomConfiguration(t *testing.T) {
	directory, shared := t.TempDir(), t.TempDir()
	files := map[string]string{
		filepath.Join(shared, "default.yaml"):           "menu: {page_size: 5}\n",
		filepath.Join(shared, "weasel.yaml"):            "style: {font_point: 14, color_scheme: dark}\npreset_color_schemes:\n  dark: {name: 深色}\n  light: {name: 浅色}\n",
		filepath.Join(directory, "default.custom.yaml"): "# 主人的方案\npatch:\n  schema_list: [{schema: rime_ice}]\n",
		filepath.Join(directory, "weasel.custom.yaml"):  "patch:\n  style/font_point: 16 # 保留说明\n  style/layout/corner_radius: 0\n  preset_color_schemes/personal: {name: 个人皮肤, back_color: 0x123456}\n",
	}
	for path, data := range files {
		if err := os.WriteFile(path, []byte(data), 0600); err != nil {
			t.Fatal(err)
		}
	}
	manager := New(directory, shared)
	view, err := manager.View()
	if err != nil {
		t.Fatal(err)
	}
	if view.Options.PageSize != 5 || view.Options.FontPoint != 16 || len(view.Themes) != 3 {
		t.Fatalf("unexpected view: %#v", view)
	}
	options := view.Options
	options.PageSize = 9
	options.FontPoint = 18
	options.ColorScheme = "personal"
	options.ColorSchemeDark = "dark"
	options.Horizontal = true
	view, err = manager.Save(options)
	if err != nil {
		t.Fatal(err)
	}
	if view.Options != options {
		t.Fatalf("saved values differ: %#v", view.Options)
	}
	for name, expected := range map[string][]string{"default.custom.yaml": {"主人的方案", "schema_list", "rime_ice", "menu/page_size: 9"}, "weasel.custom.yaml": {"保留说明", "style/layout/corner_radius: 0", "personal", "0x123456"}} {
		data, _ := os.ReadFile(filepath.Join(directory, name))
		for _, text := range expected {
			if !strings.Contains(string(data), text) {
				t.Fatalf("lost %s", text)
			}
		}
	}
	before, _ := os.ReadFile(filepath.Join(directory, "weasel.custom.yaml"))
	options.ColorScheme = "missing"
	if _, err = manager.Save(options); err == nil {
		t.Fatal("unknown theme accepted")
	}
	after, _ := os.ReadFile(filepath.Join(directory, "weasel.custom.yaml"))
	if string(before) != string(after) {
		t.Fatal("invalid update modified file")
	}
}

func TestNestedPatchUsesExistingStructure(t *testing.T) {
	document, err := read(filepath.Join(t.TempDir(), "unused"))
	if err != nil {
		t.Fatal(err)
	}
	if err = patchValue(document, "style", map[string]any{"horizontal": true, "font_point": 14}); err != nil {
		t.Fatal(err)
	}
	if err = patchValue(document, "style/font_point", 20); err != nil {
		t.Fatal(err)
	}
	patch := lookup(document.Content[0], "patch")
	if lookup(patch, "style/font_point") != nil {
		t.Fatal("created conflicting patch")
	}
	style := lookup(patch, "style")
	if decode(style, "font_point", 0) != 20 || !decode(style, "horizontal", false) {
		t.Fatal("nested patch lost settings")
	}
}
