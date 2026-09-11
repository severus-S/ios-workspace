package appearance

import (
	"encoding/json"
	"errors"
	"strings"

	"gopkg.in/yaml.v3"
)

// Archive 包含实际生效的样式及所选皮肤，不携带方案、词库或脚本。
type Archive struct {
	Options Options                    `json:"options"`
	Style   json.RawMessage            `json:"style"`
	Schemes map[string]json.RawMessage `json:"schemes"`
}

func archiveNode(raw json.RawMessage) (*yaml.Node, error) {
	if !json.Valid(raw) {
		return nil, errors.New("invalid_archive_appearance")
	}
	var document yaml.Node
	if yaml.Unmarshal(raw, &document) != nil || len(document.Content) != 1 || document.Content[0].Kind != yaml.MappingNode {
		return nil, errors.New("invalid_archive_appearance")
	}
	return document.Content[0], nil
}

func nodeJSON(node *yaml.Node) (json.RawMessage, error) {
	if node == nil {
		return nil, errors.New("archive_theme_missing")
	}
	var value any
	if err := node.Decode(&value); err != nil {
		return nil, err
	}
	return json.Marshal(value)
}

func (m *Manager) Export() (Archive, error) {
	m.mu.Lock()
	defer m.mu.Unlock()
	view, err := m.view()
	if err != nil {
		return Archive{}, err
	}
	weasel, err := m.effective("weasel")
	if err != nil {
		return Archive{}, err
	}
	result := Archive{Options: view.Options, Schemes: make(map[string]json.RawMessage)}
	if result.Style, err = nodeJSON(lookup(weasel, "style")); err != nil {
		return Archive{}, err
	}
	for _, id := range []string{view.Options.ColorScheme, view.Options.ColorSchemeDark} {
		if result.Schemes[id], err = nodeJSON(lookup(lookup(weasel, "preset_color_schemes"), id)); err != nil {
			return Archive{}, err
		}
	}
	return result, nil
}

func removePatchSubtree(document *yaml.Node, key string) {
	patch := lookup(document.Content[0], "patch")
	if patch == nil || patch.Kind != yaml.MappingNode {
		return
	}
	kept := make([]*yaml.Node, 0, len(patch.Content))
	for i := 0; i < len(patch.Content); i += 2 {
		name := patch.Content[i].Value
		if name != key && !strings.HasPrefix(name, key+"/") {
			kept = append(kept, patch.Content[i], patch.Content[i+1])
		}
	}
	patch.Content = kept
}

// 外观文件先完成校验，配置提交失败时恢复原文件，避免只导入一半。
func (m *Manager) Import(archive Archive, commit func() error) (View, error) {
	if len(archive.Schemes) > 32 {
		return View{}, errors.New("too_many_archive_themes")
	}
	return m.save(archive.Options, &archive, commit)
}
