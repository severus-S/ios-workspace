package service

import (
	"context"
	"errors"
	"os"
	"path/filepath"
	"sync"
	"time"

	"grayime/internal/appearance"
	"grayime/internal/config"
	"grayime/internal/localmodel"
	"grayime/internal/localrank"
	"grayime/internal/model"
	"grayime/internal/protocol"
	"grayime/internal/scene"
	"grayime/internal/settingsarchive"
)

// Control 在设置修改时取消旧接口的请求，配置与密钥使用同一版本快照。
type Control struct {
	ranker           *localrank.Ranker
	store            *config.Store
	mu               sync.Mutex
	provider         *model.HTTP
	providerRevision uint64
	active           map[uint64]context.CancelFunc
	next             uint64
	cache            scene.Cache
	localModel       *localmodel.Manager
	predictionGate   chan struct{}
	lastPrediction   time.Time
	appearance       *appearance.Manager
}

func (c *Control) StartRanker(ctx context.Context, root string, seal, open func([]byte) ([]byte, error)) {
	c.ranker = localrank.New(ctx, root, c.store.Directory(), c.store.RankingOptions, seal, open)
}

func NewControl(store *config.Store) *Control {
	executable, _ := os.Executable()
	return &Control{store: store, active: make(map[uint64]context.CancelFunc), localModel: localmodel.New(store.Directory()), predictionGate: make(chan struct{}, 1), appearance: appearance.New(store.Directory(), filepath.Join(filepath.Dir(executable), "data"))}
}

func (c *Control) begin(parent context.Context, screen bool) (*model.HTTP, context.Context, func(), error) {
	c.mu.Lock()
	defer c.mu.Unlock()
	view := c.store.View()
	if view.Options.Mode() != "online" || !view.Options.Enabled {
		return nil, nil, nil, errors.New("online_disabled")
	}
	if screen && !view.Options.ScreenEnabled {
		return nil, nil, nil, errors.New("screen_disabled")
	}
	if c.provider == nil || c.providerRevision != view.Revision {
		var key string
		var err error
		view, key, err = c.store.Snapshot()
		if err != nil {
			return nil, nil, nil, err
		}
		endpoint, _, err := config.Endpoints(view.Options.APIURL, view.Options.ModelsURL)
		if err != nil {
			return nil, nil, nil, err
		}
		c.provider, err = model.NewHTTPWithKey(model.Config{Endpoint: endpoint, Model: view.Options.Model, TimeoutMS: view.Options.TimeoutMS, MaxOutputTokens: view.Options.MaxOutputTokens, ExtraBody: view.Options.ExtraBody}, key)
		if err != nil {
			return nil, nil, nil, err
		}
		c.providerRevision = view.Revision
	}
	ctx, cancel := context.WithCancel(parent)
	c.next++
	id := c.next
	c.active[id] = cancel
	return c.provider, ctx, func() { cancel(); c.mu.Lock(); delete(c.active, id); c.mu.Unlock() }, nil
}

func (c *Control) Predict(parent context.Context, input protocol.PredictInput, scene *protocol.Scene, emit func(protocol.PredictionEvent) error) error {
	// 所有输入会话共享同一个生成许可，取消旧连接不允许新请求与之重叠。
	select {
	case c.predictionGate <- struct{}{}:
	case <-parent.Done():
		return parent.Err()
	}
	defer func() { <-c.predictionGate }()
	interval := time.Duration(c.store.View().Options.RequestIntervalMS) * time.Millisecond
	if delay := time.Until(c.lastPrediction.Add(interval)); delay > 0 {
		timer := time.NewTimer(delay)
		defer timer.Stop()
		select {
		case <-timer.C:
		case <-parent.Done():
			return parent.Err()
		}
	}
	if parent.Err() != nil {
		return parent.Err()
	}
	provider, ctx, cleanup, err := c.begin(parent, false)
	if err != nil {
		return err
	}
	defer cleanup()
	c.lastPrediction = time.Now()
	return provider.Predict(ctx, input, scene, emit)
}

func (c *Control) Analyze(parent context.Context, frame protocol.Frame) (protocol.Scene, error) {
	provider, ctx, cleanup, err := c.begin(parent, true)
	if err != nil {
		return protocol.Scene{}, err
	}
	defer cleanup()
	return provider.Analyze(ctx, frame)
}

func (c *Control) Handle(ctx context.Context, request protocol.Request) protocol.Response {
	response := protocol.Response{Version: 1, ID: request.ID, Status: "ok"}
	var err error
	switch request.Kind {
	case "local_rank", "rank_feedback", "local_rank_status", "local_rank_calibrate", "personal_reset", "personal_import", "personal_export":
		if c.ranker == nil {
			err = errors.New("local_rank_unavailable")
			break
		}
		switch request.Kind {
		case "local_rank":
			if mode, _ := c.store.RankingOptions(); mode != "local" {
				err = errors.New("local_ranking_disabled")
				break
			}
			deadline, cancel := context.WithDeadline(ctx, time.UnixMilli(request.DeadlineUnixMS))
			defer cancel()
			value := c.ranker.Rank(deadline, *request.LocalRank)
			response.LocalRank = &value
			if value.Error != "" {
				err = errors.New(value.Error)
			}
		case "rank_feedback":
			c.ranker.Feedback(*request.RankFeedback)
		case "personal_reset", "personal_import", "personal_export":
			err = c.ranker.Profile(ctx, request.Kind, request.ProfilePath)
		case "local_rank_status", "local_rank_calibrate":
			if request.Kind == "local_rank_calibrate" {
				c.ranker.Recalibrate()
			}
			status := c.ranker.Status()
			response.RankStatus, response.Calibration = &status, c.ranker.Calibration()
		}
	case "settings_export":
		c.mu.Lock()
		var archive settingsarchive.Document
		archive, err = settingsarchive.Export(c.store, c.appearance, request.IncludeKey)
		c.mu.Unlock()
		if err == nil {
			response.SettingsArchive = &archive
		}
	case "settings_import":
		if request.SettingsArchive.Options.LocalModelEnabled && !c.localModel.Status().Installed {
			response.Status, response.Error = "error", "local_model_not_installed"
			return response
		}
		c.mu.Lock()
		var look appearance.View
		look, err = settingsarchive.Import(c.store, c.appearance, *request.SettingsArchive)
		if err == nil {
			c.cache.Clear()
			for _, cancel := range c.active {
				cancel()
			}
			c.provider = nil
			view := c.store.View()
			local := c.localModel.Status()
			response.Config = &view
			response.Appearance = &look
			response.LocalModel = &local
		}
		c.mu.Unlock()
	case "appearance_get", "appearance_save":
		var view appearance.View
		if request.Kind == "appearance_save" {
			view, err = c.appearance.Save(*request.AppearanceUpdate)
		} else {
			view, err = c.appearance.View()
		}
		if err == nil {
			response.Appearance = &view
		}
	case "config_get":
		view := c.store.View()
		response.Config = &view
		local := c.localModel.Status()
		response.LocalModel = &local
	case "local_model_status":
		local := c.localModel.Status()
		response.LocalModel = &local
	case "config_save":
		if request.ConfigUpdate.Options.LocalModelEnabled && !c.localModel.Status().Installed {
			response.Status, response.Error = "error", "local_model_not_installed"
			return response
		}
		c.mu.Lock()
		err = c.store.Save(*request.ConfigUpdate)
		if err == nil {
			c.cache.Clear()
			for _, cancel := range c.active {
				cancel()
			}
			c.provider = nil
			view := c.store.View()
			response.Config = &view
		}
		c.mu.Unlock()
	case "models":
		query := request.ModelsQuery
		var endpoint string
		_, endpoint, err = config.Endpoints(query.APIURL, query.ModelsURL)
		key := query.APIKey
		if err == nil && query.UseSavedKey {
			var saved config.View
			saved, key, err = c.store.Snapshot()
			_, savedModels, savedErr := config.Endpoints(saved.Options.APIURL, saved.Options.ModelsURL)
			if savedErr != nil || endpoint != savedModels {
				err = errors.New("new_url_requires_key_choice")
			}
		}
		if err == nil {
			response.Models, err = model.ListModels(ctx, endpoint, key)
		}
	default:
		err = errors.New("unknown_control_request")
	}
	if err != nil {
		response.Status, response.Error = "error", err.Error()
	}
	return response
}

func (c *Control) DownloadLocalModel(ctx context.Context, update func(localmodel.Status)) error {
	return c.localModel.Download(ctx, update)
}
