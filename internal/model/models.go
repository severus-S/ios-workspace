package model

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"strings"
	"time"

	"grayime/internal/config"
)

func ListModels(ctx context.Context, endpoint, key string) ([]string, error) {
	u, err := config.ParseHTTPURL(endpoint)
	if err != nil {
		return nil, err
	}
	addresses := []string{u.String()}
	path := strings.TrimRight(u.Path, "/")
	for _, suffix := range []string{"/models", "/model"} {
		if prefix, found := strings.CutSuffix(path, suffix); found {
			if !strings.HasSuffix(prefix, "/v1") {
				u.Path, u.RawPath = prefix+"/v1"+suffix, ""
				addresses = append(addresses, u.String())
			}
			break
		}
	}
	// 两次尝试共用截止时间，保留原地址优先级和同源鉴权。
	ctx, cancel := context.WithTimeout(ctx, 10*time.Second)
	defer cancel()
	client := &http.Client{CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}
	var models []string
	for _, address := range addresses {
		models, err = listModelsAt(ctx, client, address, key)
		if err == nil && len(models) > 0 || ctx.Err() != nil {
			return models, err
		}
	}
	return models, err
}

func listModelsAt(ctx context.Context, client *http.Client, endpoint, key string) ([]string, error) {
	request, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint, nil)
	if err != nil {
		return nil, errors.New("invalid_models_request")
	}
	if key != "" {
		request.Header.Set("Authorization", "Bearer "+key)
	}
	response, err := client.Do(request)
	if err != nil {
		return nil, errors.New("models_connection_failed")
	}
	defer response.Body.Close()
	if response.StatusCode != 200 {
		return nil, fmt.Errorf("models_http_%d", response.StatusCode)
	}
	data, err := io.ReadAll(io.LimitReader(response.Body, 2*1024*1024+1))
	if err != nil || len(data) > 2*1024*1024 {
		return nil, errors.New("models_response_too_large")
	}
	var result struct {
		Data []struct {
			ID string `json:"id"`
		} `json:"data"`
	}
	if json.Unmarshal(data, &result) != nil || result.Data == nil {
		return nil, errors.New("invalid_models_response")
	}
	seen := make(map[string]bool)
	models := make([]string, 0, len(result.Data))
	for _, value := range result.Data {
		if value.ID == "" || len(value.ID) > 512 || seen[value.ID] {
			continue
		}
		seen[value.ID] = true
		models = append(models, value.ID)
		if len(models) >= 4096 {
			break
		}
	}
	return models, nil
}
