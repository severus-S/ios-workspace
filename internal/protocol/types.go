package protocol

import (
	"errors"
	"time"

	"grayime/internal/appearance"
	"grayime/internal/config"
	"grayime/internal/localmodel"
	"grayime/internal/localrank"
	"grayime/internal/settingsarchive"
)

const Version = 1
const MaxSuggestions = 8

// SceneKey 不包含按键版本，同一页面内的输入可以复用已完成的场景分析。
type SceneKey struct {
	Target string `json:"target"`
	Epoch  uint64 `json:"epoch"`
	Config string `json:"config"`
}

func (k SceneKey) Valid() bool { return k.Target != "" && k.Epoch > 0 && k.Config != "" }

type Snapshot struct {
	ID                 string   `json:"id"`
	Session            string   `json:"session"`
	FocusEpoch         uint64   `json:"focus_epoch"`
	CompositionVersion uint64   `json:"composition_version"`
	CandidateVersion   uint64   `json:"candidate_version"`
	Input              string   `json:"input"`
	Caret              int      `json:"caret"`
	Schema             string   `json:"schema"`
	Scene              SceneKey `json:"scene"`
}

type Candidate struct {
	ID    string `json:"id"`
	Text  string `json:"text"`
	Start int    `json:"start"`
	End   int    `json:"end"`
}

type PredictInput struct {
	Snapshot          Snapshot    `json:"snapshot"`
	Candidates        []Candidate `json:"candidates"`
	Context           string      `json:"context"`
	ContextAfter      string      `json:"context_after,omitempty"`
	CompositionPrefix string      `json:"composition_prefix,omitempty"`
	PendingInput      string      `json:"pending_input,omitempty"`
	AllowCorrections  bool        `json:"allow_corrections"`
	AllowAssociations bool        `json:"allow_associations"`
}

// Proposal 是模型提议，原生宿主按当前拼音或语义联想模式校验后才成为候选。
type Proposal struct {
	Text      string   `json:"text"`
	Syllables []string `json:"syllables"`
}

type Suggestion struct {
	Text string `json:"text"`
}

// Complete=false 表示当前行的预览，不能作为可选候选上屏。
type PredictionEvent struct {
	Text      string
	Complete  bool
	Rejection string
}

type Scene struct {
	Topic     string     `json:"topic"`
	Terms     []string   `json:"terms"`
	Proposals []Proposal `json:"proposals"`
}

type Frame struct {
	Key   SceneKey `json:"key"`
	MIME  string   `json:"mime"`
	Image []byte   `json:"image"`
	TTLMS int      `json:"ttl_ms"`
}

type Request struct {
	LocalRank        *localrank.Input          `json:"local_rank,omitempty"`
	RankFeedback     *localrank.Feedback       `json:"rank_feedback,omitempty"`
	ProfilePath      string                    `json:"profile_path,omitempty"`
	Confirm          bool                      `json:"confirm,omitempty"`
	Version          int                       `json:"version"`
	ID               string                    `json:"id"`
	Kind             string                    `json:"kind"`
	DeadlineUnixMS   int64                     `json:"deadline_unix_ms"`
	Predict          *PredictInput             `json:"predict,omitempty"`
	Frame            *Frame                    `json:"frame,omitempty"`
	CancelID         string                    `json:"cancel_id,omitempty"`
	ConfigUpdate     *config.Update            `json:"config_update,omitempty"`
	ModelsQuery      *config.ModelsQuery       `json:"models_query,omitempty"`
	AppearanceUpdate *appearance.Options       `json:"appearance_update,omitempty"`
	IncludeKey       bool                      `json:"include_key,omitempty"`
	SettingsArchive  *settingsarchive.Document `json:"settings_archive,omitempty"`
}

type Response struct {
	LocalRank       *localrank.Result         `json:"local_rank,omitempty"`
	RankStatus      *localrank.Metrics        `json:"rank_status,omitempty"`
	Calibration     *localrank.Calibration    `json:"calibration,omitempty"`
	Version         int                       `json:"version"`
	ID              string                    `json:"id"`
	Status          string                    `json:"status"`
	Snapshot        *Snapshot                 `json:"snapshot,omitempty"`
	Suggestions     []Suggestion              `json:"suggestions,omitempty"`
	Preview         string                    `json:"preview,omitempty"`
	Rejections      []string                  `json:"rejections,omitempty"`
	Sequence        int                       `json:"sequence"`
	Scene           *Scene                    `json:"scene,omitempty"`
	SceneKey        *SceneKey                 `json:"scene_key,omitempty"`
	Cached          bool                      `json:"cached"`
	ElapsedMS       int64                     `json:"elapsed_ms"`
	Error           string                    `json:"error,omitempty"`
	Config          *config.View              `json:"config,omitempty"`
	Models          []string                  `json:"models,omitempty"`
	LocalModel      *localmodel.Status        `json:"local_model,omitempty"`
	Appearance      *appearance.View          `json:"appearance,omitempty"`
	SettingsArchive *settingsarchive.Document `json:"settings_archive,omitempty"`
}

func (r Request) Validate(now time.Time) error {
	if r.Version != Version || r.ID == "" || len(r.ID) > 128 {
		return errors.New("invalid_envelope")
	}
	if r.Kind == "cancel" {
		if r.CancelID == "" {
			return errors.New("missing_cancel_id")
		}
		return nil
	}
	if r.Kind == "clear_scene" {
		return nil
	}
	switch r.Kind {
	case "local_rank_status", "local_rank_calibrate":
		return nil
	case "personal_reset", "personal_import", "personal_export":
		if (r.Kind != "personal_export" && !r.Confirm) || len(r.ProfilePath) > 2048 {
			return errors.New("invalid_profile_operation")
		}
		return nil
	case "rank_feedback":
		if r.RankFeedback == nil || len(r.RankFeedback.Receipt) == 0 || len(r.RankFeedback.Receipt) > 32 || len(r.RankFeedback.Skipped) > 12 {
			return errors.New("invalid_rank_feedback")
		}
		return nil
	}
	if r.Kind == "config_get" || r.Kind == "local_model_status" || r.Kind == "local_model_download" || r.Kind == "appearance_get" || r.Kind == "settings_export" {
		return nil
	}
	if r.Kind == "settings_import" {
		if r.SettingsArchive == nil {
			return errors.New("missing_settings_archive")
		}
		return r.SettingsArchive.Validate()
	}
	if r.Kind == "appearance_save" {
		if r.AppearanceUpdate == nil {
			return errors.New("missing_appearance_update")
		}
		return r.AppearanceUpdate.Validate()
	}
	if r.Kind == "config_save" {
		if r.ConfigUpdate == nil {
			return errors.New("missing_config_update")
		}
		return r.ConfigUpdate.Options.Validate()
	}
	if r.Kind == "models" {
		if r.ModelsQuery == nil {
			return errors.New("missing_models_query")
		}
		return nil
	}
	if r.DeadlineUnixMS <= now.UnixMilli() {
		return errors.New("expired")
	}
	if r.DeadlineUnixMS > now.Add(time.Minute).UnixMilli() {
		return errors.New("invalid_deadline")
	}
	switch r.Kind {
	case "local_rank":
		p := r.LocalRank
		if p == nil || len(p.Composition) == 0 || len(p.Composition) > 512 || len(p.Before)+len(p.After) > 512 || len(p.App) > 128 ||
			len(p.Candidates) == 0 || len(p.Candidates) > 128 {
			return errors.New("invalid_local_rank_input")
		}
		seen := make(map[int]bool, len(p.Candidates))
		for _, c := range p.Candidates {
			if c.ID < 0 || c.ID >= 128 || seen[c.ID] || c.Text == "" || len(c.Text) > 2048 || c.Start < 0 || c.End <= c.Start || c.End > len(p.Composition) {
				return errors.New("invalid_local_rank_candidate")
			}
			seen[c.ID] = true
		}
	case "predict":
		if r.Predict == nil || r.Frame != nil {
			return errors.New("invalid_predict")
		}
		p := r.Predict
		if len(p.PendingInput) > 512 || len(p.CompositionPrefix) > 2048 || len(p.Context)+len(p.ContextAfter) > 4*4096 {
			return errors.New("invalid_prediction_context")
		}
		s := p.Snapshot
		if s.ID == "" || s.Session == "" || s.Schema == "" || s.FocusEpoch == 0 || s.CompositionVersion == 0 || s.CandidateVersion == 0 || s.Input == "" || len(s.Input) > 512 || s.Caret < 0 || s.Caret > len(s.Input) || !s.Scene.Valid() || len(p.Candidates) > 64 {
			return errors.New("invalid_snapshot")
		}
		seen := make(map[string]bool)
		for _, c := range p.Candidates {
			if c.ID == "" || seen[c.ID] || c.Text == "" || len(c.Text) > 2048 || c.Start < 0 || c.End <= c.Start || c.End > len(s.Input) {
				return errors.New("invalid_candidate")
			}
			seen[c.ID] = true
		}
	case "scene":
		if r.Frame == nil || r.Predict != nil || !r.Frame.Key.Valid() || r.Frame.TTLMS < 1 || r.Frame.TTLMS > 60000 {
			return errors.New("invalid_frame")
		}
	default:
		return errors.New("unknown_kind")
	}
	return nil
}
