// Package localmodel 只在明确的下载请求中联网，普通输入和设置查询不下载模型。
package localmodel

import (
	"context"
	"crypto/sha256"
	_ "embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"sync"
	"time"
)

//go:embed catalog.json
var catalog []byte

type Spec struct {
	Name       string `json:"name"`
	Filename   string `json:"filename"`
	URL        string `json:"url"`
	Source     string `json:"source"`
	Size       int64  `json:"size"`
	SHA256     string `json:"sha256"`
	ReleaseAPI string `json:"release_api,omitempty"`
	ReleaseTag string `json:"release_tag,omitempty"`
	AssetID    int64  `json:"asset_id,omitempty"`
}
type Status struct {
	Name       string `json:"name"`
	Installed  bool   `json:"installed"`
	Downloaded int64  `json:"downloaded"`
	Size       int64  `json:"size"`
	Stage      string `json:"stage"`
	Source     string `json:"source"`
}
type receipt struct {
	SHA256   string `json:"sha256"`
	Modified int64  `json:"modified_unix_nano"`
	Size     int64  `json:"size,omitempty"`
	AssetID  int64  `json:"asset_id,omitempty"`
}
type Manager struct {
	directory string
	spec      Spec
	download  sync.Mutex
	client    *http.Client
}

func New(directory string) *Manager {
	var spec Spec
	if err := json.Unmarshal(catalog, &spec); err != nil {
		panic(err)
	}
	return &Manager{directory: directory, spec: spec, client: &http.Client{}}
}
func (m *Manager) Status() Status {
	value := Status{Name: m.spec.Name, Size: m.spec.Size, Stage: "not_installed", Source: m.spec.Source}
	info, err := os.Stat(filepath.Join(m.directory, m.spec.Filename))
	if err != nil || !info.Mode().IsRegular() {
		return value
	}
	var saved receipt
	raw, err := os.ReadFile(filepath.Join(m.directory, "local-model.json"))
	if err == nil && json.Unmarshal(raw, &saved) == nil {
		// 旧收据没有大小字段，其校验值仍须与当时内置的版本对应。
		if saved.Size == 0 && saved.SHA256 == m.spec.SHA256 {
			saved.Size = m.spec.Size
		}
		if validChecksum(saved.SHA256) && saved.Size > 0 && saved.Size == info.Size() && saved.Modified == info.ModTime().UnixNano() {
			value.Installed, value.Stage, value.Downloaded, value.Size = true, "ready", info.Size(), saved.Size
		}
	}
	return value
}
func (m *Manager) Download(ctx context.Context, progress func(Status)) error {
	if !m.download.TryLock() {
		return errors.New("local_model_download_in_progress")
	}
	defer m.download.Unlock()
	if ready := m.Status(); ready.Installed {
		progress(ready)
		return nil
	}
	spec, err := m.downloadSpec(ctx)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(m.directory, 0700); err != nil {
		return err
	}
	request, err := http.NewRequestWithContext(ctx, http.MethodGet, spec.URL, nil)
	if err != nil {
		return err
	}
	request.Header.Set("User-Agent", "Gray-IME/0.1")
	response, err := m.client.Do(request)
	if err != nil {
		return err
	}
	defer response.Body.Close()
	if response.StatusCode != http.StatusOK {
		return errors.New("local_model_download_http_error")
	}
	if response.ContentLength >= 0 && response.ContentLength != spec.Size {
		return errors.New("local_model_release_changed")
	}
	path := filepath.Join(m.directory, spec.Filename)
	temporary := path + ".download"
	file, err := os.OpenFile(temporary, os.O_CREATE|os.O_TRUNC|os.O_WRONLY, 0600)
	if err != nil {
		return err
	}
	defer func() { file.Close(); os.Remove(temporary) }()
	hash := sha256.New()
	value := Status{Name: spec.Name, Size: spec.Size, Stage: "downloading", Source: spec.Source}
	progress(value)
	buffer := make([]byte, 64*1024)
	last := time.Now()
	for {
		if err := ctx.Err(); err != nil {
			return err
		}
		count, readErr := response.Body.Read(buffer)
		if count > 0 {
			value.Downloaded += int64(count)
			if value.Downloaded > spec.Size {
				return errors.New("local_model_release_changed")
			}
			if _, err := file.Write(buffer[:count]); err != nil {
				return err
			}
			hash.Write(buffer[:count])
			if time.Since(last) >= 200*time.Millisecond {
				progress(value)
				last = time.Now()
			}
		}
		if readErr == io.EOF {
			break
		}
		if readErr != nil {
			return readErr
		}
	}
	if value.Downloaded != spec.Size || hex.EncodeToString(hash.Sum(nil)) != spec.SHA256 {
		return errors.New("local_model_checksum_failed")
	}
	if err := file.Sync(); err != nil {
		return err
	}
	if err := file.Close(); err != nil {
		return err
	}
	if err := os.Rename(temporary, path); err != nil {
		return err
	}
	info, err := os.Stat(path)
	if err != nil {
		return err
	}
	saved, _ := json.Marshal(receipt{SHA256: spec.SHA256, Size: spec.Size, AssetID: spec.AssetID, Modified: info.ModTime().UnixNano()})
	if err := os.WriteFile(filepath.Join(m.directory, "local-model.json"), saved, 0600); err != nil {
		return err
	}
	progress(m.Status())
	return nil
}
