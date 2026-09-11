package localmodel

import (
	"context"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"strings"
	"time"
)

func validChecksum(value string) bool {
	decoded, err := hex.DecodeString(value)
	return err == nil && len(decoded) == 32
}

func (m *Manager) downloadSpec(ctx context.Context) (Spec, error) {
	spec := m.spec
	if spec.ReleaseAPI == "" {
		return spec, nil
	}
	// LTS 标签下的同名附件会被替换，只在明确下载时查询当前发布信息。
	ctx, cancel := context.WithTimeout(ctx, 15*time.Second)
	defer cancel()
	request, err := http.NewRequestWithContext(ctx, http.MethodGet, spec.ReleaseAPI, nil)
	if err != nil {
		return Spec{}, err
	}
	request.Header.Set("User-Agent", "Gray-IME/0.1")
	request.Header.Set("Accept", "application/vnd.github+json")
	response, err := m.client.Do(request)
	if err != nil {
		return Spec{}, err
	}
	defer response.Body.Close()
	if response.StatusCode != http.StatusOK {
		return Spec{}, errors.New("local_model_download_http_error")
	}
	var release struct {
		Tag    string `json:"tag_name"`
		Assets []struct {
			ID     int64  `json:"id"`
			Name   string `json:"name"`
			State  string `json:"state"`
			Size   int64  `json:"size"`
			Digest string `json:"digest"`
			URL    string `json:"browser_download_url"`
		} `json:"assets"`
	}
	if err := json.NewDecoder(io.LimitReader(response.Body, 1024*1024)).Decode(&release); err != nil {
		return Spec{}, errors.New("local_model_release_changed")
	}
	if release.Tag == spec.ReleaseTag {
		for _, asset := range release.Assets {
			if asset.Name != spec.Filename {
				continue
			}
			checksum, ok := strings.CutPrefix(asset.Digest, "sha256:")
			// 仅接受所选官方附件，不能用失效的内置校验值放行新文件。
			if asset.ID <= 0 || asset.State != "uploaded" || asset.Size <= 0 || asset.URL != spec.URL || !ok || !validChecksum(checksum) {
				break
			}
			spec.AssetID, spec.Size, spec.SHA256 = asset.ID, asset.Size, strings.ToLower(checksum)
			return spec, nil
		}
	}
	return Spec{}, errors.New("local_model_release_changed")
}
