package scene

import (
	"bytes"
	"crypto/sha256"
	"errors"
	"image"
	_ "image/jpeg"
	_ "image/png"
	"strings"
	"sync"
	"time"

	"grayime/internal/protocol"
)

type Cache struct {
	mu          sync.Mutex
	key         protocol.SceneKey
	fingerprint [32]byte
	generation  uint64
	pending     bool
	expires     time.Time
	value       *protocol.Scene
}

func ValidateFrame(frame protocol.Frame) error {
	if len(frame.Image) == 0 || len(frame.Image) > 4*1024*1024 {
		return errors.New("invalid_image_size")
	}
	config, format, err := image.DecodeConfig(bytes.NewReader(frame.Image))
	if err != nil || (format != "png" && format != "jpeg") || frame.MIME != "image/"+format || config.Width < 1 || config.Height < 1 || int64(config.Width)*int64(config.Height) > 16*1024*1024 {
		return errors.New("invalid_image")
	}
	return nil
}

// Begin 返回 cached、pending 或 analyze，相同图像的在途分析也不会重复上传。
func (c *Cache) Begin(frame protocol.Frame, now time.Time) (uint64, string, *protocol.Scene) {
	c.mu.Lock()
	defer c.mu.Unlock()
	fingerprint := sha256.Sum256(frame.Image)
	if c.key == frame.Key && c.fingerprint == fingerprint && now.Before(c.expires) {
		if c.value != nil {
			return c.generation, "cached", clone(c.value)
		}
		if c.pending {
			return c.generation, "pending", nil
		}
	}
	c.generation++
	c.key, c.fingerprint, c.expires = frame.Key, fingerprint, now.Add(time.Duration(frame.TTLMS)*time.Millisecond)
	c.value, c.pending = nil, true
	return c.generation, "analyze", nil
}

func (c *Cache) Complete(generation uint64, value *protocol.Scene, now time.Time) bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	if generation != c.generation {
		return false
	}
	c.pending = false
	if value == nil || !now.Before(c.expires) {
		return false
	}
	c.value = clone(value)
	return true
}

func (c *Cache) Lookup(key protocol.SceneKey, now time.Time) *protocol.Scene {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.key != key || !now.Before(c.expires) {
		return nil
	}
	return clone(c.value)
}

func (c *Cache) Clear() {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.generation++
	c.value, c.pending = nil, false
	c.key = protocol.SceneKey{}
}

func clone(value *protocol.Scene) *protocol.Scene {
	if value == nil {
		return nil
	}
	copy := *value
	copy.Terms = append([]string(nil), value.Terms...)
	copy.Proposals = make([]protocol.Proposal, len(value.Proposals))
	for i, p := range value.Proposals {
		copy.Proposals[i] = p
		copy.Proposals[i].Syllables = append([]string(nil), p.Syllables...)
	}
	return &copy
}

// 场景建议从第二位开始参与排序，宿主仍需复核输入范围和本地读音。
func Suggestions(input protocol.PredictInput, value *protocol.Scene) []protocol.Suggestion {
	if value == nil {
		return nil
	}
	var result []protocol.Suggestion
	for _, term := range value.Terms {
		for _, candidate := range input.Candidates {
			if candidate.Text == term {
				result = append(result, protocol.Suggestion{CandidateID: candidate.ID})
				if len(result) == protocol.MaxSuggestions {
					return result
				}
			}
		}
	}
	start := 0
	if len(input.Candidates) > 0 {
		start = input.Candidates[0].Start
	}
	if start > input.Snapshot.Caret {
		return result
	}
	raw := input.Snapshot.Input[start:input.Snapshot.Caret]
	// 首个原型只预取连续全拼；显式音节边界交给原生方案验证。
	if raw == "" || strings.IndexFunc(raw, func(c rune) bool { return c < 'a' || c > 'z' }) >= 0 {
		return result
	}
	for _, proposal := range value.Proposals {
		if strings.HasPrefix(strings.Join(proposal.Syllables, ""), raw) {
			result = append(result, protocol.Suggestion{Proposal: &proposal})
			if len(result) == protocol.MaxSuggestions {
				return result
			}
		}
	}
	return result
}
