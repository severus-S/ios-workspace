package localrank

import (
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"encoding/json"
	"errors"
	"math"
	"os"
	"path/filepath"
	"slices"
	"sort"
	"strings"
	"time"
)

type protection func([]byte) ([]byte, error)

type weight struct {
	Value float64
	Day   int64
}

type profile struct {
	Version                              int
	Salt                                 [32]byte
	Weights                              map[uint64]weight
	Updates, Samples, First, Corrections uint64
	LastTraining                         time.Time
}

type personal struct {
	file       string
	seal, open protection
	data       profile
	seen       map[[32]byte]time.Time
	dirty      bool
}

func newProfile() profile {
	p := profile{Version: 1, Weights: make(map[uint64]weight)}
	if _, err := rand.Read(p.Salt[:]); err != nil {
		panic(err)
	}
	return p
}

func openPersonal(directory string, seal, open protection) *personal {
	p := &personal{file: filepath.Join(directory, "local-ai", "personalization.dpapi"), seal: seal, open: open, seen: make(map[[32]byte]time.Time)}
	for _, path := range []string{p.file, p.file + ".previous"} {
		if value, err := p.read(path); err == nil {
			p.data = value
			return p
		}
	}
	p.data = newProfile()
	return p
}

func boundedFile(path string, limit int64) ([]byte, error) {
	info, err := os.Stat(path)
	if err != nil {
		return nil, err
	}
	if !info.Mode().IsRegular() || info.Size() > limit {
		return nil, errors.New("invalid_file_size")
	}
	return os.ReadFile(path)
}

func (p *personal) read(path string) (profile, error) {
	var value profile
	sealed, err := boundedFile(path, 8<<20)
	if err != nil {
		return value, err
	}
	data, err := p.open(sealed)
	if err != nil || json.Unmarshal(data, &value) != nil || value.Version != 1 || len(value.Weights) > 65536 || value.Weights == nil || value.Salt == [32]byte{} {
		return profile{}, errors.New("invalid_personalization_snapshot")
	}
	for _, w := range value.Weights {
		if math.IsNaN(w.Value) || math.IsInf(w.Value, 0) || math.Abs(w.Value) > 2 || w.Day <= 0 {
			return profile{}, errors.New("invalid_personalization_weight")
		}
	}
	return value, nil
}

func atomicFile(path string, data []byte) error {
	dir := filepath.Dir(path)
	if err := os.MkdirAll(dir, 0700); err != nil {
		return err
	}
	file, err := os.CreateTemp(dir, ".local-ai-*.tmp")
	if err != nil {
		return err
	}
	defer os.Remove(file.Name())
	if _, err = file.Write(data); err == nil {
		err = file.Sync()
	}
	closeErr := file.Close()
	if err != nil {
		return err
	}
	if closeErr != nil {
		return closeErr
	}
	return replaceSnapshot(file.Name(), path)
}

func (p *personal) save() error {
	if !p.dirty {
		return nil
	}
	data, err := json.Marshal(p.data)
	if err != nil {
		return err
	}
	sealed, err := p.seal(data)
	if err != nil {
		return err
	}
	// Rotate only a validated checkpoint. Preserve the backup after recovering a corrupt file.
	if _, err := p.read(p.file); err == nil {
		existing, err := boundedFile(p.file, 8<<20)
		if err != nil {
			return err
		}
		if err = atomicFile(p.file+".previous", existing); err != nil {
			return err
		}
	}
	if err = atomicFile(p.file, sealed); err != nil {
		return err
	}
	p.dirty = false
	return nil
}

type feature struct {
	Key   uint64
	Scale float64
}

func (p *personal) features(raw, before, after, app, text string) []feature {
	var features []feature
	add := func(value string, scale float64) {
		data := append(p.data.Salt[:32:32], value...)
		digest := sha256.Sum256(data)
		features = append(features, feature{binary.LittleEndian.Uint64(digest[:8]), scale})
	}
	add("candidate\x00"+text, 0.22)
	add("pinyin\x00"+raw+"\x00"+text, 0.35)
	left := []rune(before)
	for n := 1; n <= min(3, len(left)); n++ {
		add("left\x00"+string(left[len(left)-n:])+"\x00"+text, 0.55)
	}
	right := []rune(after)
	if len(right) > 0 {
		add("right\x00"+string(right[:1])+"\x00"+text, 0.45)
	}
	if app != "" {
		add("app\x00"+app+"\x00"+text, 0.22)
	}
	rs := []rune(text)
	if len(rs) > 1 {
		add("prefix\x00"+string(rs[:2]), 0.12)
		add("suffix\x00"+string(rs[len(rs)-2:]), 0.12)
	}
	return features
}

func day(now time.Time) int64 { return now.Unix() / 86400 }

func decayed(w weight, today int64, retention int) float64 {
	days := max(int64(0), today-w.Day)
	if days >= int64(retention) {
		return 0
	}
	return w.Value * math.Exp2(-float64(days)/float64(max(1, retention/3)))
}

func (p *personal) score(features []feature, today int64, retention int) float64 {
	var score float64
	for _, f := range features {
		score += f.Scale * decayed(p.data.Weights[f.Key], today, retention)
	}
	return max(-2, min(2, score))
}

func (p *personal) train(positive []feature, negatives [][]feature, implicit bool, now time.Time, retention, cap int) {
	if len(positive) == 0 {
		return
	}
	data := binary.LittleEndian.AppendUint64(nil, positive[0].Key)
	for _, f := range positive {
		data = binary.LittleEndian.AppendUint64(data, f.Key)
	}
	signature := sha256.Sum256(data)
	if prior, exists := p.seen[signature]; exists && now.Sub(prior) < 2*time.Second {
		return
	}
	if len(p.seen) >= 1024 {
		clear(p.seen)
	}
	p.seen[signature] = now
	today := day(now)
	strength := 0.18
	if implicit {
		strength = 0.025
	}
	update := func(items []feature, magnitude float64) {
		for _, f := range items {
			w := decayed(p.data.Weights[f.Key], today, retention)
			p.data.Weights[f.Key] = weight{max(-2, min(2, w*0.995+magnitude*f.Scale)), today}
		}
	}
	if len(negatives) == 0 {
		update(positive, strength/(1+math.Exp(p.score(positive, today, retention))))
	} else {
		for _, negative := range negatives {
			margin := p.score(positive, today, retention) - p.score(negative, today, retention)
			gradient := strength / float64(len(negatives)) / (1 + math.Exp(margin))
			update(positive, gradient)
			update(negative, -gradient)
		}
	}
	p.data.Updates++
	p.data.Samples++
	if implicit {
		p.data.First++
	}
	if len(negatives) > 0 {
		p.data.Corrections++
	}
	p.data.LastTraining = now
	p.dirty = true
	p.prune(today, retention, cap)
}

func (p *personal) prune(today int64, retention, cap int) {
	for k, w := range p.data.Weights {
		if decayed(w, today, retention) == 0 {
			delete(p.data.Weights, k)
			p.dirty = true
		}
	}
	if len(p.data.Weights) <= cap {
		return
	}
	keys := make([]uint64, 0, len(p.data.Weights))
	for key := range p.data.Weights {
		keys = append(keys, key)
	}
	sort.Slice(keys, func(i, j int) bool {
		first, second := math.Abs(decayed(p.data.Weights[keys[i]], today, retention)), math.Abs(decayed(p.data.Weights[keys[j]], today, retention))
		if first == second {
			return keys[i] < keys[j]
		}
		return first > second
	})
	for _, key := range keys[cap:] {
		delete(p.data.Weights, key)
	}
	p.dirty = true
}

func excluded(app string, list []string) bool {
	return app == "" || slices.ContainsFunc(list, func(exclusion string) bool {
		return strings.EqualFold(app, strings.TrimSpace(exclusion))
	})
}

func sensitive(text string) bool {
	lower := strings.ToLower(text)
	for _, mark := range []string{"apikey", "api_key", "api key", "secret", "token", "bearer ", "sk-", "ghp_", "验证码", "密码", "银行卡", "身份证"} {
		if strings.Contains(lower, mark) {
			return true
		}
	}
	digits, ascii := 0, 0
	for _, r := range text {
		if r >= '0' && r <= '9' || r >= '０' && r <= '９' {
			digits++
		} else if r != ' ' && r != '-' {
			digits = 0
		}
		if r < 128 && (r >= '0' && r <= '9' || r >= 'A' && r <= 'Z' || r >= 'a' && r <= 'z' || r == '_' || r == '-') {
			ascii++
		} else {
			ascii = 0
		}
		if digits >= 4 || ascii >= 24 {
			return true
		}
	}
	return false
}
