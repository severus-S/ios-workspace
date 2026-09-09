package microsoftimport

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"
)

type Batch struct {
	ID            string   `json:"id"`
	Created       string   `json:"created"`
	ParserVersion int      `json:"parser_version"`
	Active        bool     `json:"active"`
	Sources       []Source `json:"sources"`
	Entries       []Entry  `json:"entries"`
}
type Summary struct {
	ID                string `json:"id"`
	Active            bool   `json:"active"`
	Learned           int    `json:"learned_records"`
	Phrases           int    `json:"phrase_records"`
	References        int    `json:"reference_records"`
	CoveredReferences int    `json:"covered_references"`
	RequiresDeploy    bool   `json:"requires_deploy"`
}
type index struct {
	Version       int               `json:"version"`
	Batches       []string          `json:"batches"`
	ManagedHashes map[string]string `json:"managed_hashes"`
}
type Manager struct{ directory string }

func New(directory string) *Manager { return &Manager{directory: directory} }
func (m *Manager) load() (index, error) {
	result := index{Version: 1, ManagedHashes: map[string]string{}}
	data, err := os.ReadFile(filepath.Join(m.directory, "imports", "index.json"))
	if errors.Is(err, os.ErrNotExist) {
		return result, nil
	}
	if err != nil {
		return result, err
	}
	if json.Unmarshal(data, &result) != nil || result.Version != 1 {
		return result, errors.New("invalid_import_index")
	}
	return result, nil
}
func summary(batch Batch) Summary {
	result := Summary{ID: batch.ID, Active: batch.Active, RequiresDeploy: true}
	for _, entry := range batch.Entries {
		if entry.Status == "covered" {
			result.CoveredReferences++
		} else if entry.Status != "active" {
			result.References++
		} else if entry.Kind == "learned" {
			result.Learned++
		} else if entry.Kind == "phrase" {
			result.Phrases++
		}
	}
	return result
}
func readBatch(path string) (Batch, error) {
	var result Batch
	data, err := os.ReadFile(path)
	if err != nil {
		return result, err
	}
	err = json.Unmarshal(data, &result)
	return result, err
}
func writeJSON(path string, value any) error {
	data, err := json.MarshalIndent(value, "", "  ")
	if err != nil {
		return err
	}
	return atomicWrite(path, append(data, '\n'))
}
func atomicWrite(path string, data []byte) error {
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return err
	}
	temporary, err := os.CreateTemp(filepath.Dir(path), ".gray-import-*")
	if err != nil {
		return err
	}
	name := temporary.Name()
	defer os.Remove(name)
	if _, err = temporary.Write(data); err != nil {
		temporary.Close()
		return err
	}
	if err = temporary.Close(); err != nil {
		return err
	}
	return replaceFile(name, path)
}
func (m *Manager) batchPath(id string) (string, error) {
	if filepath.Base(id) != id || !strings.HasPrefix(id, "ms-") {
		return "", errors.New("invalid_batch_id")
	}
	return filepath.Join(m.directory, "imports", id, "batch.json"), nil
}
func (m *Manager) lock() (func(), error) {
	dir := filepath.Join(m.directory, "imports")
	if err := os.MkdirAll(dir, 0700); err != nil {
		return nil, err
	}
	path := filepath.Join(dir, ".write-lock")
	file, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if err != nil {
		return nil, errors.New("import_operation_busy")
	}
	file.Close()
	return func() { os.Remove(path) }, nil
}

func (m *Manager) Import(paths []string) (Summary, error) {
	unlock, err := m.lock()
	if err != nil {
		return Summary{}, err
	}
	defer unlock()
	current, err := m.load()
	if err != nil {
		return Summary{}, err
	}
	batch := Batch{Created: time.Now().UTC().Format(time.RFC3339), ParserVersion: 1, Active: true}
	raw := map[string][]byte{}
	for _, path := range paths {
		data, err := os.ReadFile(path)
		if err != nil {
			return Summary{}, err
		}
		name := filepath.Base(path)
		if _, found := raw[name]; found {
			return Summary{}, errors.New("duplicate_source_filename")
		}
		source, entries, err := Parse(name, data)
		if err != nil {
			return Summary{}, fmt.Errorf("%s: %w", name, err)
		}
		batch.Sources = append(batch.Sources, source)
		batch.Entries = append(batch.Entries, entries...)
		raw[name] = data
	}
	if len(batch.Sources) == 0 {
		return Summary{}, errors.New("no_import_sources")
	}
	sort.Slice(batch.Sources, func(i, j int) bool { return batch.Sources[i].Name < batch.Sources[j].Name })
	signature, _ := json.Marshal(batch.Sources)
	batch.ID = "ms-" + hash(signature)[:16]
	for _, id := range current.Batches {
		if id == batch.ID {
			path, _ := m.batchPath(id)
			existing, err := readBatch(path)
			if err != nil {
				return Summary{}, err
			}
			return summary(existing), nil
		}
	}
	represented := map[string]bool{}
	for _, entry := range batch.Entries {
		if entry.Status == "active" {
			represented[entry.Text] = true
		}
	}
	for i := range batch.Entries {
		entry := &batch.Entries[i]
		if entry.Kind == "reference" && represented[entry.Text] {
			entry.Status = "covered"
			entry.Reason = "already_present_in_dat"
		}
	}
	batchPath, _ := m.batchPath(batch.ID)
	if err := writeJSON(batchPath, batch); err != nil {
		return Summary{}, err
	}
	for name, data := range raw {
		if err := atomicWrite(filepath.Join(filepath.Dir(batchPath), "sources", name), data); err != nil {
			return Summary{}, err
		}
	}
	current.Batches = append(current.Batches, batch.ID)
	if err := m.render(&current); err != nil {
		return Summary{}, err
	}
	return summary(batch), nil
}
func (m *Manager) List() ([]Summary, error) {
	current, err := m.load()
	if err != nil {
		return nil, err
	}
	result := []Summary{}
	for _, id := range current.Batches {
		path, err := m.batchPath(id)
		if err != nil {
			return nil, err
		}
		batch, err := readBatch(path)
		if err != nil {
			return nil, err
		}
		result = append(result, summary(batch))
	}
	return result, nil
}
func (m *Manager) Undo(id string) (Summary, error) {
	unlock, err := m.lock()
	if err != nil {
		return Summary{}, err
	}
	defer unlock()
	current, err := m.load()
	if err != nil {
		return Summary{}, err
	}
	found := false
	for _, existing := range current.Batches {
		if existing == id {
			found = true
		}
	}
	if !found {
		return Summary{}, errors.New("batch_not_found")
	}
	path, err := m.batchPath(id)
	if err != nil {
		return Summary{}, err
	}
	batch, err := readBatch(path)
	if err != nil {
		return Summary{}, err
	}
	before := batch
	batch.Active = false
	if err := writeJSON(path, batch); err != nil {
		return Summary{}, err
	}
	if err := m.render(&current); err != nil {
		_ = writeJSON(path, before)
		return Summary{}, err
	}
	return summary(batch), nil
}
func (m *Manager) render(current *index) error {
	learned := map[string]Entry{}
	phrases := map[string]Entry{}
	for _, id := range current.Batches {
		path, err := m.batchPath(id)
		if err != nil {
			return err
		}
		batch, err := readBatch(path)
		if err != nil {
			return err
		}
		if !batch.Active {
			continue
		}
		for _, entry := range batch.Entries {
			if entry.Status != "active" {
				continue
			}
			key := entry.Text + "\t" + entry.Code
			if entry.Kind == "learned" {
				learned[key] = entry
			} else if entry.Kind == "phrase" {
				previous, exists := phrases[key]
				if !exists || entry.Rank < previous.Rank {
					phrases[key] = entry
				}
			}
		}
	}
	keys := func(entries map[string]Entry) []string {
		result := make([]string, 0, len(entries))
		for key := range entries {
			result = append(result, key)
		}
		sort.Strings(result)
		return result
	}
	var words, shortcuts, readings strings.Builder
	words.WriteString("# Gray-IME 管理的导入词汇；原始词频未知，不覆盖基础词表频率。\n---\nname: gray_user_words\nversion: '" + time.Now().UTC().Format(time.RFC3339Nano) + "'\nsort: by_weight\nuse_preset_vocabulary: false\n...\n")
	for _, key := range keys(learned) {
		words.WriteString(key + "\n")
	}
	readingRows := map[string]Entry{}
	for _, entry := range learned {
		characters, codes := []rune(entry.Text), strings.Fields(entry.Code)
		if len(characters) == len(codes) {
			for i, char := range characters {
				readingRows[string(char)+"\t"+codes[i]] = entry
			}
		}
	}
	readings.WriteString("---\nname: gray_user_readings\nversion: '" + time.Now().UTC().Format(time.RFC3339Nano) + "'\nsort: original\nuse_preset_vocabulary: false\n...\n")
	for _, key := range keys(readingRows) {
		readings.WriteString(key + "\n")
	}
	shortcuts.WriteString("# Rime table\n# coding: utf-8\n#@/db_name\tgray_user_phrases.txt\n#@/db_type\ttabledb\n")
	for _, key := range keys(phrases) {
		entry := phrases[key]
		fmt.Fprintf(&shortcuts, "%s\t%d\n", key, 10-entry.Rank)
	}
	files := map[string][]byte{"gray_user_words.dict.yaml": []byte(words.String()), "gray_user_phrases.txt": []byte(shortcuts.String()), "gray_user_readings.dict.yaml": []byte(readings.String())}
	originals := map[string][]byte{}
	for name := range files {
		data, err := os.ReadFile(filepath.Join(m.directory, name))
		if err != nil && !errors.Is(err, os.ErrNotExist) {
			return err
		}
		if err == nil {
			if expected, ok := current.ManagedHashes[name]; !ok || hash(data) != expected {
				return fmt.Errorf("managed_file_modified: %s", name)
			}
			originals[name] = data
		}
	}
	rollback := func() {
		for name := range files {
			if old, ok := originals[name]; ok {
				_ = atomicWrite(filepath.Join(m.directory, name), old)
			} else {
				_ = os.Remove(filepath.Join(m.directory, name))
			}
		}
	}
	for name, data := range files {
		if err := atomicWrite(filepath.Join(m.directory, name), data); err != nil {
			rollback()
			return err
		}
	}
	current.ManagedHashes = map[string]string{}
	for name, data := range files {
		current.ManagedHashes[name] = hash(data)
	}
	if err := writeJSON(filepath.Join(m.directory, "imports", "index.json"), current); err != nil {
		rollback()
		return err
	}
	return nil
}
