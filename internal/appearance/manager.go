package appearance

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"sync"

	"gopkg.in/yaml.v3"
)

type Options struct {
	PageSize         int    `json:"page_size"`
	FontPoint        int    `json:"font_point"`
	LabelFontPoint   int    `json:"label_font_point"`
	CommentFontPoint int    `json:"comment_font_point"`
	FontFace         string `json:"font_face"`
	Horizontal       bool   `json:"horizontal"`
	ColorScheme      string `json:"color_scheme"`
	ColorSchemeDark  string `json:"color_scheme_dark"`
}
type Theme struct {
	ID   string `json:"id"`
	Name string `json:"name"`
}
type View struct {
	Options Options `json:"options"`
	Themes  []Theme `json:"themes"`
}
type Manager struct {
	mu                sync.Mutex
	directory, shared string
}

func New(directory, shared string) *Manager { return &Manager{directory: directory, shared: shared} }
func (o Options) Validate() error {
	if o.PageSize < 1 || o.PageSize > 10 || o.FontPoint < 8 || o.FontPoint > 72 || o.LabelFontPoint < 8 || o.LabelFontPoint > 72 || o.CommentFontPoint < 8 || o.CommentFontPoint > 72 || len(o.FontFace) > 4096 || strings.ContainsAny(o.FontFace, "\r\n\x00") {
		return errors.New("invalid_appearance_limits")
	}
	return nil
}
func read(path string) (*yaml.Node, error) {
	data, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		data = nil
	} else if err != nil {
		return nil, err
	}
	var document yaml.Node
	if err = yaml.Unmarshal(data, &document); err != nil {
		return nil, err
	}
	if len(document.Content) == 0 {
		document.Kind = yaml.DocumentNode
		document.Content = []*yaml.Node{{Kind: yaml.MappingNode, Tag: "!!map"}}
	}
	if document.Content[0].Kind != yaml.MappingNode {
		return nil, errors.New("invalid_appearance_yaml")
	}
	return &document, nil
}
func lookup(node *yaml.Node, key string) *yaml.Node {
	if node == nil || node.Kind != yaml.MappingNode {
		return nil
	}
	for i := 0; i < len(node.Content); i += 2 {
		if node.Content[i].Value == key {
			return node.Content[i+1]
		}
	}
	return nil
}
func set(node *yaml.Node, key string, value *yaml.Node) {
	for i := 0; i < len(node.Content); i += 2 {
		if node.Content[i].Value == key {
			node.Content[i+1] = value
			return
		}
	}
	node.Content = append(node.Content, &yaml.Node{Kind: yaml.ScalarNode, Tag: "!!str", Value: key}, value)
}
func applyPath(node *yaml.Node, path []string, value *yaml.Node) {
	if len(path) == 1 {
		set(node, path[0], value)
		return
	}
	child := lookup(node, path[0])
	if child == nil || child.Kind != yaml.MappingNode {
		child = &yaml.Node{Kind: yaml.MappingNode, Tag: "!!map"}
		set(node, path[0], child)
	}
	applyPath(child, path[1:], value)
}
func (m *Manager) effective(name string) (*yaml.Node, error) {
	base, err := read(filepath.Join(m.shared, name+".yaml"))
	if err != nil {
		return nil, err
	}
	if len(base.Content[0].Content) == 0 {
		base, err = read(filepath.Join(m.directory, "build", name+".yaml"))
		if err != nil {
			return nil, err
		}
	}
	custom, err := read(filepath.Join(m.directory, name+".custom.yaml"))
	if err != nil {
		return nil, err
	}
	patch := lookup(custom.Content[0], "patch")
	if patch != nil {
		if patch.Kind != yaml.MappingNode {
			return nil, errors.New("invalid_appearance_patch")
		}
		for i := 0; i < len(patch.Content); i += 2 {
			applyPath(base.Content[0], strings.Split(patch.Content[i].Value, "/"), patch.Content[i+1])
		}
	}
	return base.Content[0], nil
}
func decode[T any](node *yaml.Node, key string, fallback T) T {
	value := lookup(node, key)
	if value == nil {
		return fallback
	}
	var result T
	if value.Decode(&result) != nil {
		return fallback
	}
	return result
}
func (m *Manager) view() (View, error) {
	base, err := m.effective("default")
	if err != nil {
		return View{}, err
	}
	weasel, err := m.effective("weasel")
	if err != nil {
		return View{}, err
	}
	style := lookup(weasel, "style")
	if style == nil {
		return View{}, errors.New("appearance_schema_unavailable")
	}
	font := decode(style, "font_point", 14)
	scheme := decode(style, "color_scheme", "")
	view := View{Options: Options{PageSize: decode(lookup(base, "menu"), "page_size", 5), FontPoint: font, LabelFontPoint: decode(style, "label_font_point", font), CommentFontPoint: decode(style, "comment_font_point", font), FontFace: decode(style, "font_face", ""), Horizontal: decode(style, "horizontal", false), ColorScheme: scheme, ColorSchemeDark: decode(style, "color_scheme_dark", scheme)}}
	themes := lookup(weasel, "preset_color_schemes")
	if themes != nil && themes.Kind == yaml.MappingNode {
		for i := 0; i < len(themes.Content); i += 2 {
			id := themes.Content[i].Value
			view.Themes = append(view.Themes, Theme{ID: id, Name: decode(themes.Content[i+1], "name", id)})
		}
	}
	sort.Slice(view.Themes, func(i, j int) bool { return view.Themes[i].ID < view.Themes[j].ID })
	return view, nil
}
func (m *Manager) View() (View, error) { m.mu.Lock(); defer m.mu.Unlock(); return m.view() }

// 修改实际 patch 的对应位置，保留注释、其他皮肤与用户自定义键。
func patchValue(document *yaml.Node, key string, value any) error {
	patch := lookup(document.Content[0], "patch")
	if patch == nil {
		patch = &yaml.Node{Kind: yaml.MappingNode, Tag: "!!map"}
		set(document.Content[0], "patch", patch)
	}
	if patch.Kind != yaml.MappingNode {
		return errors.New("invalid_appearance_patch")
	}
	var encoded yaml.Node
	if node, ok := value.(*yaml.Node); ok {
		encoded = *node
	} else if err := encoded.Encode(value); err != nil {
		return err
	}
	if existing := lookup(patch, key); existing != nil {
		encoded.HeadComment = existing.HeadComment
		encoded.LineComment = existing.LineComment
		set(patch, key, &encoded)
		return nil
	}
	parts := strings.Split(key, "/")
	for split := len(parts) - 1; split > 0; split-- {
		if parent := lookup(patch, strings.Join(parts[:split], "/")); parent != nil && parent.Kind == yaml.MappingNode {
			applyPath(parent, parts[split:], &encoded)
			return nil
		}
	}
	set(patch, key, &encoded)
	return nil
}
func encode(document *yaml.Node) ([]byte, error) {
	var buffer bytes.Buffer
	encoder := yaml.NewEncoder(&buffer)
	encoder.SetIndent(2)
	err := encoder.Encode(document)
	encoder.Close()
	return buffer.Bytes(), err
}
func write(path string, data []byte) error {
	file, err := os.CreateTemp(filepath.Dir(path), ".appearance-*.tmp")
	if err != nil {
		return err
	}
	name := file.Name()
	defer os.Remove(name)
	if _, err = file.Write(data); err == nil {
		err = file.Sync()
	}
	closeErr := file.Close()
	if err != nil {
		return err
	}
	if closeErr != nil {
		return closeErr
	}
	return os.Rename(name, path)
}
func (m *Manager) Save(options Options) (View, error) {
	return m.save(options, nil, nil)
}

func (m *Manager) save(options Options, archive *Archive, commit func() error) (View, error) {
	if err := options.Validate(); err != nil {
		return View{}, err
	}
	m.mu.Lock()
	defer m.mu.Unlock()
	current, err := m.view()
	if err != nil {
		return View{}, err
	}
	themes := map[string]bool{}
	for _, theme := range current.Themes {
		themes[theme.ID] = true
	}
	if archive != nil {
		for id := range archive.Schemes {
			themes[id] = true
		}
	}
	if !themes[options.ColorScheme] || !themes[options.ColorSchemeDark] {
		return View{}, errors.New("unknown_color_scheme")
	}
	paths := []string{filepath.Join(m.directory, "default.custom.yaml"), filepath.Join(m.directory, "weasel.custom.yaml")}
	updates := []map[string]any{{"menu/page_size": options.PageSize}, {"style/font_point": options.FontPoint, "style/label_font_point": options.LabelFontPoint, "style/comment_font_point": options.CommentFontPoint, "style/font_face": options.FontFace, "style/horizontal": options.Horizontal, "style/color_scheme": options.ColorScheme, "style/color_scheme_dark": options.ColorSchemeDark}}
	if archive != nil {
		style, err := archiveNode(archive.Style)
		if err != nil {
			return View{}, err
		}
		updates[1]["style"] = style
		for id, raw := range archive.Schemes {
			if id == "" || strings.ContainsAny(id, "/\x00") {
				return View{}, errors.New("invalid_archive_theme")
			}
			node, err := archiveNode(raw)
			if err != nil {
				return View{}, err
			}
			updates[1]["preset_color_schemes/"+id] = node
		}
	}
	payloads := make([][]byte, len(paths))
	originals := make([][]byte, len(paths))
	existed := make([]bool, len(paths))
	for i, path := range paths {
		originals[i], err = os.ReadFile(path)
		existed[i] = err == nil
		if err != nil && !errors.Is(err, os.ErrNotExist) {
			return View{}, err
		}
		document, err := read(path)
		if err != nil {
			return View{}, err
		}
		if archive != nil && i == 1 {
			removePatchSubtree(document, "style")
			for id := range archive.Schemes {
				removePatchSubtree(document, "preset_color_schemes/"+id)
			}
		}
		keys := make([]string, 0, len(updates[i]))
		for key := range updates[i] {
			keys = append(keys, key)
		}
		sort.Strings(keys)
		for _, key := range keys {
			if err = patchValue(document, key, updates[i][key]); err != nil {
				return View{}, err
			}
		}
		payloads[i], err = encode(document)
		if err != nil {
			return View{}, err
		}
	}
	rollback := func(written int, cause error) (View, error) {
		for i := 0; i < written; i++ {
			var restore error
			if existed[i] {
				restore = write(paths[i], originals[i])
			} else {
				restore = os.Remove(paths[i])
			}
			if restore != nil {
				cause = errors.Join(cause, fmt.Errorf("appearance_rollback_failed: %w", restore))
			}
		}
		return View{}, cause
	}
	for i, path := range paths {
		if err = write(path, payloads[i]); err != nil {
			return rollback(i, err)
		}
	}
	view, err := m.view()
	if err != nil {
		return rollback(len(paths), err)
	}
	if commit != nil {
		if err = commit(); err != nil {
			return rollback(len(paths), err)
		}
	}
	return view, nil
}
