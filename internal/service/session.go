package service

import (
	"context"
	"errors"
	"io"
	"net"
	"sync"
	"time"

	"grayime/internal/localmodel"
	"grayime/internal/model"
	"grayime/internal/protocol"
	"grayime/internal/scene"
)

type task struct {
	id     string
	cancel context.CancelFunc
}

type Session struct {
	provider model.Provider
	control  *Control
	cache    scene.Cache
	cacheRef *scene.Cache
	mu       sync.Mutex
	writeMu  sync.Mutex
	running  map[string]*task
	wg       sync.WaitGroup
}

func New(provider model.Provider) *Session {
	session := &Session{provider: provider, running: make(map[string]*task)}
	session.cacheRef = &session.cache
	return session
}

func NewManaged(control *Control) *Session {
	session := New(control)
	session.control = control
	session.cacheRef = &control.cache
	return session
}

func (s *Session) Serve(ctx context.Context, conn net.Conn) error {
	ctx, cancel := context.WithCancel(ctx)
	defer cancel()
	stopClose := context.AfterFunc(ctx, func() { _ = conn.Close() })
	defer stopClose()
	defer func() { cancel(); _ = conn.Close(); s.wg.Wait() }()
	for {
		var request protocol.Request
		if err := protocol.Read(conn, &request); err != nil {
			if errors.Is(err, io.EOF) || ctx.Err() != nil {
				return nil
			}
			return err
		}
		response := protocol.Response{Version: protocol.Version, ID: request.ID, Status: "ok"}
		if err := request.Validate(time.Now()); err != nil {
			response.Status, response.Error = "error", err.Error()
			s.write(conn, response)
			continue
		}
		if request.Kind == "local_model_download" && s.control != nil {
			s.wg.Add(1)
			go func() {
				defer s.wg.Done()
				err := s.control.DownloadLocalModel(ctx, func(value localmodel.Status) {
					s.write(conn, protocol.Response{Version: protocol.Version, ID: request.ID, Status: "partial", LocalModel: &value})
				})
				result := s.control.Handle(ctx, protocol.Request{ID: request.ID, Kind: "local_model_status"})
				if err != nil {
					result.Status, result.Error = "error", err.Error()
				}
				s.write(conn, result)
			}()
			continue
		}
		switch request.Kind {
		case "local_rank", "rank_feedback", "local_rank_status", "local_rank_calibrate", "personal_reset", "personal_import", "personal_export",
			"config_get", "config_save", "models", "local_model_status", "local_model_download",
			"appearance_get", "appearance_save", "settings_export", "settings_import":
			if s.control == nil {
				response.Status, response.Error = "error", "settings_unavailable_in_demo"
			} else {
				response = s.control.Handle(ctx, request)
			}
			s.write(conn, response)
			continue
		}
		if request.Kind == "cancel" {
			s.mu.Lock()
			for _, running := range s.running {
				if running.id == request.CancelID {
					running.cancel()
				}
			}
			s.mu.Unlock()
			s.write(conn, response)
			continue
		}
		if request.Kind == "clear_scene" {
			s.cacheRef.Clear()
			s.mu.Lock()
			if running := s.running["scene"]; running != nil {
				running.cancel()
			}
			s.mu.Unlock()
			s.write(conn, response)
			continue
		}
		lane := "scene"
		var generation uint64
		if request.Kind == "scene" {
			if err := scene.ValidateFrame(*request.Frame); err != nil {
				response.Status, response.Error = "error", err.Error()
				s.write(conn, response)
				continue
			}
			var state string
			generation, state, response.Scene = s.cacheRef.Begin(*request.Frame, time.Now())
			response.SceneKey = &request.Frame.Key
			if state != "analyze" {
				response.Cached = state == "cached"
				if state == "pending" {
					response.Status = "pending"
				}
				s.write(conn, response)
				continue
			}
		} else {
			lane = "predict/" + request.Predict.Snapshot.Session
		}
		taskCtx, taskCancel := context.WithDeadline(ctx, time.UnixMilli(request.DeadlineUnixMS))
		running := &task{id: request.ID, cancel: taskCancel}
		s.mu.Lock()
		if prior := s.running[lane]; prior != nil {
			prior.cancel()
		}
		s.running[lane] = running
		s.mu.Unlock()
		s.wg.Add(1)
		go func() {
			defer s.wg.Done()
			defer taskCancel()
			started := time.Now()
			result := protocol.Response{Version: protocol.Version, ID: request.ID, Status: "ok"}
			var err error
			if request.Kind == "scene" {
				var value protocol.Scene
				value, err = s.provider.Analyze(taskCtx, *request.Frame)
				if err == nil {
					err = model.ValidateScene(value)
				}
				result.SceneKey = &request.Frame.Key
				if err == nil && taskCtx.Err() == nil {
					result.Scene = &value
				}
				if !s.cacheRef.Complete(generation, result.Scene, time.Now()) && err == nil {
					result.Status = "discarded"
					result.Scene = nil
				}
			} else {
				result, err = s.predict(taskCtx, conn, request, lane, running, started)
			}
			s.mu.Lock()
			current := s.running[lane] == running
			if current {
				delete(s.running, lane)
			}
			s.mu.Unlock()
			if !current || taskCtx.Err() != nil {
				result.Status, result.Suggestions, result.Scene, result.Preview = "discarded", nil, nil, ""
			} else if err != nil {
				result.Status, result.Error = "error", err.Error()
			}
			result.ElapsedMS = time.Since(started).Milliseconds()
			s.write(conn, result)
		}()
	}
}

func (s *Session) predict(ctx context.Context, conn net.Conn, request protocol.Request, lane string, running *task, started time.Time) (protocol.Response, error) {
	result := protocol.Response{Version: protocol.Version, ID: request.ID, Status: "ok", Snapshot: &request.Predict.Snapshot}
	seen := make(map[string]bool)
	emit := func(event protocol.PredictionEvent) error {
		if ctx.Err() != nil {
			return ctx.Err()
		}
		s.mu.Lock()
		current := s.running[lane] == running
		s.mu.Unlock()
		if !current {
			return context.Canceled
		}
		result.Preview = ""
		if event.Rejection != "" {
			if len(result.Rejections) < 16 {
				result.Rejections = append(result.Rejections, event.Rejection)
			}
		} else if event.Complete {
			if !seen[event.Text] && len(result.Suggestions) < protocol.MaxSuggestions {
				seen[event.Text] = true
				result.Suggestions = append(result.Suggestions, protocol.Suggestion{Text: event.Text})
			}
		} else {
			result.Preview = event.Text
		}
		result.Sequence++
		partial := result
		partial.Status, partial.ElapsedMS = "partial", time.Since(started).Milliseconds()
		s.write(conn, partial)
		return nil
	}
	cachedScene := s.cacheRef.Lookup(request.Predict.Snapshot.Scene, time.Now())
	// 新文字语境可能已经转换话题，不能被旧画面的缓存建议覆盖。
	if request.Predict.Context == "" {
		cached := scene.Suggestions(*request.Predict, cachedScene)
		if len(cached) > 0 {
			result.Cached = true
			for _, suggestion := range cached {
				if err := emit(protocol.PredictionEvent{Text: suggestion.Text, Complete: true}); err != nil {
					return result, err
				}
			}
			return result, nil
		}
	}
	err := s.provider.Predict(ctx, *request.Predict, cachedScene, emit)
	result.Preview = ""
	result.Sequence++
	return result, err
}

func (s *Session) write(conn net.Conn, response protocol.Response) {
	s.writeMu.Lock()
	defer s.writeMu.Unlock()
	_ = conn.SetWriteDeadline(time.Now().Add(5 * time.Second))
	if protocol.Write(conn, response) != nil {
		_ = conn.Close()
	}
}
