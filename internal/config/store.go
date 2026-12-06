package config

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"sync"
)

type document struct {
	Version      int     `json:"version"`
	Revision     uint64  `json:"revision"`
	Options      Options `json:"options"`
	ProtectedKey []byte  `json:"protected_key,omitempty"`
}

type Store struct {
	mu    sync.RWMutex
	path  string
	value document
}

func (s *Store) Directory() string { return filepath.Dir(s.path) }

func (s *Store) RankingOptions() (string, LocalRanking) {
	s.mu.RLock()
	defer s.mu.RUnlock()
	return s.value.Options.Mode(), s.value.Options.Ranking.Resolved()
}

func Open(directory string) (*Store, error) {
	if err := os.MkdirAll(directory, 0700); err != nil {
		return nil, err
	}
	s := &Store{path: filepath.Join(directory, "settings.json"), value: document{Version: 1, Revision: 1, Options: Defaults()}}
	data, err := os.ReadFile(s.path)
	if errors.Is(err, os.ErrNotExist) {
		return s, nil
	}
	if err != nil {
		return nil, err
	}
	if len(data) > 128*1024 || json.Unmarshal(data, &s.value) != nil || s.value.Version != 1 {
		return nil, errors.New("invalid_settings_file")
	}
	if err := s.value.Options.Validate(); err != nil {
		return nil, err
	}
	return s, nil
}

func (s *Store) View() View {
	s.mu.RLock()
	defer s.mu.RUnlock()
	encoded, _ := json.Marshal(s.value.Options)
	var options Options
	_ = json.Unmarshal(encoded, &options)
	return View{Options: options, HasKey: len(s.value.ProtectedKey) > 0, Revision: s.value.Revision}
}

func (s *Store) Key() (string, error) {
	s.mu.RLock()
	protected := append([]byte(nil), s.value.ProtectedKey...)
	s.mu.RUnlock()
	if len(protected) == 0 {
		return "", nil
	}
	plain, err := unprotect(protected)
	return string(plain), err
}

func (s *Store) Snapshot() (View, string, error) {
	s.mu.RLock()
	encoded, _ := json.Marshal(s.value.Options)
	view := View{HasKey: len(s.value.ProtectedKey) > 0, Revision: s.value.Revision}
	_ = json.Unmarshal(encoded, &view.Options)
	protected := append([]byte(nil), s.value.ProtectedKey...)
	s.mu.RUnlock()
	plain, err := unprotect(protected)
	return view, string(plain), err
}

func (s *Store) Save(update Update) error {
	if err := update.Options.Validate(); err != nil {
		return err
	}
	if len(update.APIKey) > 8192 {
		return errors.New("key_too_long")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	key := s.value.ProtectedKey
	switch update.KeyAction {
	case "keep":
		if len(key) > 0 && update.Options.APIURL != s.value.Options.APIURL {
			return errors.New("new_url_requires_key_choice")
		}
	case "clear":
		key = nil
	case "replace":
		var err error
		key, err = protect([]byte(update.APIKey))
		if err != nil {
			return err
		}
	default:
		return errors.New("invalid_key_action")
	}
	next := document{Version: 1, Revision: s.value.Revision + 1, Options: update.Options, ProtectedKey: key}
	data, err := json.MarshalIndent(next, "", "  ")
	if err != nil || len(data) > 128*1024 {
		return errors.New("settings_too_large")
	}
	temporary, err := os.CreateTemp(filepath.Dir(s.path), ".settings-*.tmp")
	if err != nil {
		return err
	}
	name := temporary.Name()
	defer os.Remove(name)
	if _, err = temporary.Write(data); err == nil {
		err = temporary.Sync()
	}
	closeErr := temporary.Close()
	if err != nil {
		return err
	}
	if closeErr != nil {
		return closeErr
	}
	if err := os.Rename(name, s.path); err != nil {
		return err
	}
	s.value = next
	return nil
}
