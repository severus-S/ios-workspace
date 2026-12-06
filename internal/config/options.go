package config

import (
	"encoding/json"
	"errors"
	"net/url"
	"strings"
)

// Options 只保存用户可编辑的设置，密钥由 Store 单独使用 DPAPI 保护。
type Options struct {
	RankingMode       string                     `json:"ranking_mode,omitempty"`
	Ranking           LocalRanking               `json:"ranking"`
	Enabled           bool                       `json:"enabled"`
	LocalModelEnabled bool                       `json:"local_model_enabled"`
	APIURL            string                     `json:"api_url"`
	ModelsURL         string                     `json:"models_url"`
	Model             string                     `json:"model"`
	TimeoutMS         int                        `json:"timeout_ms"`
	MaxOutputTokens   int                        `json:"max_output_tokens"`
	DebounceMS        int                        `json:"debounce_ms"`
	RequestIntervalMS int                        `json:"request_interval_ms"`
	AllowCorrections  bool                       `json:"allow_corrections"`
	AllowAssociations bool                       `json:"allow_associations"`
	CloudFirst        bool                       `json:"cloud_first"`
	ContextChars      int                        `json:"context_chars"`
	ScreenEnabled     bool                       `json:"screen_enabled"`
	ScreenIntervalMS  int                        `json:"screen_interval_ms"`
	ScreenTTLMS       int                        `json:"screen_ttl_ms"`
	ExtraBody         map[string]json.RawMessage `json:"extra_body"`
}

type LocalRanking struct {
	Model          string   `json:"model"`
	Device         string   `json:"device"`
	Threads        int      `json:"threads"`
	Pool           int      `json:"pool"`
	BudgetMS       int      `json:"budget_ms"`
	ContextChars   int      `json:"context_chars"`
	PauseLearning  bool     `json:"pause_learning"`
	DisableDynamic bool     `json:"disable_dynamic"`
	Strength       int      `json:"strength"`
	SceneLearning  bool     `json:"scene_learning"`
	ExcludedApps   []string `json:"excluded_apps"`
	RetentionDays  int      `json:"retention_days"`
	MaxFeatures    int      `json:"max_features"`
}

func (o Options) Mode() string {
	if o.RankingMode == "" {
		return "local"
	}
	return o.RankingMode
}

func (r LocalRanking) Resolved() LocalRanking {
	if r.Model == "" {
		r.Model = "auto"
	}
	if r.Device == "" {
		r.Device = "auto"
	}
	if r.Pool == 0 {
		r.Pool = 64
	}
	if r.BudgetMS == 0 {
		r.BudgetMS = 30
	}
	if r.ContextChars == 0 {
		r.ContextChars = 48
	}
	if r.Strength == 0 {
		r.Strength = 50
	}
	if r.RetentionDays == 0 {
		r.RetentionDays = 90
	}
	if r.MaxFeatures == 0 {
		r.MaxFeatures = 32768
	}
	return r
}

func (r LocalRanking) Validate() error {
	r = r.Resolved()
	if (r.Model != "auto" && r.Model != "8M" && r.Model != "25M") ||
		(r.Device != "auto" && r.Device != "cpu" && r.Device != "cuda") ||
		(r.Pool != 32 && r.Pool != 64 && r.Pool != 128) ||
		r.Threads < 0 || r.Threads > 8 || r.BudgetMS < 5 || r.BudgetMS > 250 ||
		r.ContextChars < 1 || r.ContextChars > 64 || r.Strength < 1 || r.Strength > 100 ||
		r.RetentionDays < 1 || r.RetentionDays > 365 || r.MaxFeatures < 1024 || r.MaxFeatures > 65536 || len(r.ExcludedApps) > 64 {
		return errors.New("invalid_local_ranking")
	}
	for _, app := range r.ExcludedApps {
		if len(app) > 128 || strings.ContainsAny(app, "/\\\r\n") {
			return errors.New("invalid_learning_exclusion")
		}
	}
	return nil
}

type View struct {
	Options  Options `json:"options"`
	HasKey   bool    `json:"has_key"`
	Revision uint64  `json:"revision"`
}

type Update struct {
	Options   Options `json:"options"`
	KeyAction string  `json:"key_action"`
	APIKey    string  `json:"api_key"`
}

type ModelsQuery struct {
	APIURL      string `json:"api_url"`
	ModelsURL   string `json:"models_url"`
	APIKey      string `json:"api_key"`
	UseSavedKey bool   `json:"use_saved_key"`
}

func Defaults() Options {
	return Options{RankingMode: "local", Ranking: (LocalRanking{}).Resolved(), TimeoutMS: 3000, MaxOutputTokens: 512, DebounceMS: 600, RequestIntervalMS: 1000, AllowCorrections: true, AllowAssociations: true, ContextChars: 1000,
		ScreenIntervalMS: 5000, ScreenTTLMS: 15000, ExtraBody: make(map[string]json.RawMessage)}
}

func ParseHTTPURL(value string) (*url.URL, error) {
	u, err := url.Parse(strings.TrimSpace(value))
	if err != nil || u.Host == "" || u.User != nil || u.Fragment != "" || (u.Scheme != "http" && u.Scheme != "https") {
		return nil, errors.New("invalid_url")
	}
	return u, nil
}

// 完整 responses 地址明确选择 Responses；基础地址保持原来的 Chat 协议。
func Endpoints(apiURL, modelsURL string) (string, string, error) {
	u, err := ParseHTTPURL(apiURL)
	if err != nil {
		return "", "", err
	}
	u.Path = strings.TrimRight(u.Path, "/")
	base := strings.TrimSuffix(u.Path, "/chat/completions")
	if strings.HasSuffix(u.Path, "/responses") {
		base = strings.TrimSuffix(u.Path, "/responses")
	} else {
		u.Path = base + "/chat/completions"
	}
	u.RawPath = ""
	completion := u.String()
	u.Path = base + "/models"
	if modelsURL != "" {
		u, err = ParseHTTPURL(modelsURL)
		if err != nil {
			return "", "", err
		}
	}
	return completion, u.String(), nil
}

func (o Options) Validate() error {
	switch o.Mode() {
	case "local", "rime", "online":
	default:
		return errors.New("invalid_ranking_mode")
	}
	if err := o.Ranking.Validate(); err != nil {
		return err
	}
	if o.RequestIntervalMS < 100 || o.RequestIntervalMS > 60000 {
		return errors.New("invalid_request_interval")
	}
	if o.TimeoutMS < 100 || o.TimeoutMS > 60000 || o.MaxOutputTokens < 1 || o.MaxOutputTokens > 4096 || o.DebounceMS < 0 || o.DebounceMS > 2000 || o.ContextChars < 0 || o.ContextChars > 4096 || o.ScreenIntervalMS < 1000 || o.ScreenIntervalMS > 60000 || o.ScreenTTLMS < 1000 || o.ScreenTTLMS > 60000 {
		return errors.New("invalid_limits")
	}
	if len(o.Model) > 512 || len(o.APIURL) > 4096 || len(o.ModelsURL) > 4096 {
		return errors.New("invalid_settings_size")
	}
	if o.APIURL != "" {
		if _, _, err := Endpoints(o.APIURL, o.ModelsURL); err != nil {
			return err
		}
	}
	if o.Enabled && (o.APIURL == "" || o.Model == "") {
		return errors.New("url_and_model_required")
	}
	for key, raw := range o.ExtraBody {
		switch key {
		case "model", "messages", "input", "instructions", "stream", "max_tokens", "max_output_tokens", "tools", "tool_choice", "previous_response_id", "conversation", "background":
			return errors.New("reserved_parameter: " + key)
		}
		if !json.Valid(raw) {
			return errors.New("invalid_parameter_json")
		}
	}
	return nil
}
