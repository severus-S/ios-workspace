package localrank

import (
	"context"
	"crypto/sha256"
	_ "embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"math"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
	"unicode/utf8"

	ort "github.com/yalue/onnxruntime_go"
)

//go:embed models.json
var modelManifest []byte

type ModelRelease struct {
	Revision string            `json:"revision"`
	Files    map[string]string `json:"files"`
}

func Releases() map[string]ModelRelease {
	var releases map[string]ModelRelease
	if err := json.Unmarshal(modelManifest, &releases); err != nil {
		panic(err)
	}
	return releases
}

const (
	CPU  = "CPUExecutionProvider"
	CUDA = "CUDAExecutionProvider"
)

type modelInfo struct {
	Layers, Heads, Width, BOS, UNK int64
	HeadDim                        int64 `json:"head_dim"`
	Positions                      int64 `json:"max_positions"`
	ContextSize                    int   `json:"context_chars"`
}

type cache struct {
	tensors []ort.Value
	nodes   int
}

func (c *cache) clear() {
	for _, value := range c.tensors {
		if value != nil {
			_ = value.Destroy()
		}
	}
	*c = cache{}
}

type prefix struct {
	parent, token int
}

type Graph struct {
	session        *ort.DynamicAdvancedSession
	info           modelInfo
	vocab          map[rune]int64
	context        cache
	step           cache
	history        []int64
	index          map[prefix]int
	Name, Provider string
	Revision       string
	Size           int64
}

var inputNames = []string{"cache_k", "cache_v", "cache_h", "cache_z", "nodes", "positions", "visible", "candidates", "steps", "lengths"}
var outputNames = []string{"scores", "next_k", "next_v", "next_h", "next_z"}

func InitRuntime(library string) error {
	ort.SetSharedLibraryPath(library)
	return ort.InitializeEnvironment(ort.WithLogLevelError())
}

func OpenGraph(directory, name, provider string, threads int) (*Graph, error) {
	release, ok := Releases()[name]
	if !ok {
		return nil, errors.New("unknown_model")
	}
	g := &Graph{Name: name, Provider: provider, Revision: release.Revision, vocab: make(map[rune]int64)}
	for file, digest := range release.Files {
		handle, err := os.Open(filepath.Join(directory, file))
		if err != nil {
			return nil, fmt.Errorf("%s: %w", file, err)
		}
		hash := sha256.New()
		size, err := io.Copy(hash, io.LimitReader(handle, 128<<20))
		_ = handle.Close()
		if err != nil || hex.EncodeToString(hash.Sum(nil)) != digest {
			return nil, fmt.Errorf("model_checksum_failed: %s", file)
		}
		if file == "lm_step.ort" {
			g.Size = size
		}
	}
	metadata, err := os.ReadFile(filepath.Join(directory, "model.json"))
	if err != nil {
		return nil, err
	}
	if err = json.Unmarshal(metadata, &g.info); err != nil {
		return nil, err
	}
	data, err := os.ReadFile(filepath.Join(directory, "vocab.json"))
	if err != nil {
		return nil, err
	}
	var vocab struct{ Tokens []string }
	if err = json.Unmarshal(data, &vocab); err != nil {
		return nil, err
	}
	for i, token := range vocab.Tokens {
		r, n := utf8.DecodeRuneInString(token)
		if n > 0 && n == len(token) {
			g.vocab[r] = int64(i)
		}
	}
	options, err := ort.NewSessionOptions()
	if err != nil {
		return nil, err
	}
	defer options.Destroy()
	if err = options.SetIntraOpNumThreads(threads); err != nil {
		return nil, err
	}
	if err = options.AddSessionConfigEntry("session.intra_op.allow_spinning", "0"); err != nil {
		return nil, err
	}
	if err = options.AddSessionConfigEntry("session.inter_op.allow_spinning", "0"); err != nil {
		return nil, err
	}
	if provider == CUDA {
		// A successful session must execute without falling back to CPU kernels.
		if err = options.AddSessionConfigEntry("session.disable_cpu_ep_fallback", "1"); err != nil {
			return nil, err
		}
		cuda, err := ort.NewCUDAProviderOptions()
		if err != nil {
			return nil, err
		}
		defer cuda.Destroy()
		if err = options.AppendExecutionProviderCUDA(cuda); err != nil {
			return nil, err
		}
	} else if provider != CPU {
		return nil, errors.New("unknown_provider")
	}
	g.session, err = ort.NewDynamicAdvancedSession(filepath.Join(directory, "lm_step.ort"), inputNames, outputNames, options)
	if err != nil {
		return nil, err
	}
	return g, nil
}

func (g *Graph) Close() {
	g.Clear()
	_ = g.session.Destroy()
}

func (g *Graph) Clear() {
	g.context.clear()
	g.step.clear()
	g.history = nil
	g.index = nil
}

type stepInput struct {
	nodes, positions, candidates, steps, lengths []int64
	visible                                      []bool
	width                                        int
}

func (g *Graph) run(ctx context.Context, previous cache, in stepInput) ([]float32, cache, error) {
	n, m, b := int64(len(in.nodes)), int64(previous.nodes), int64(len(in.lengths))
	inputs := append(make([]ort.Value, 0, 10), previous.tensors...)
	if previous.nodes == 0 {
		inputs = append(inputs,
			tensor[float32](ort.NewShape(g.info.Layers, g.info.Heads, 0, g.info.HeadDim), nil),
			tensor[float32](ort.NewShape(g.info.Layers, g.info.Heads, 0, g.info.HeadDim), nil),
			tensor[float32](ort.NewShape(0, g.info.Width), nil),
			tensor[float32](ort.NewShape(0), nil))
	}
	inputs = append(inputs,
		tensor(ort.NewShape(n), in.nodes), tensor(ort.NewShape(n), in.positions),
		tensor(ort.NewShape(n, m+n), in.visible),
		tensor(ort.NewShape(b, int64(in.width)), in.candidates),
		tensor(ort.NewShape(b, int64(in.width)), in.steps), tensor(ort.NewShape(b), in.lengths))
	defer destroy(inputs[len(previous.tensors):])
	for _, value := range inputs {
		if value == nil {
			return nil, cache{}, errors.New("tensor_allocation_failed")
		}
	}
	if err := ctx.Err(); err != nil {
		return nil, cache{}, err
	}
	options, err := ort.NewRunOptions()
	if err != nil {
		return nil, cache{}, err
	}
	defer options.Destroy()
	stopped := make(chan struct{})
	stop := context.AfterFunc(ctx, func() { _ = options.Terminate(); close(stopped) })
	outputs := make([]ort.Value, 5)
	err = g.session.RunWithOptions(inputs, outputs, options)
	if !stop() {
		<-stopped
	}
	if err == nil {
		err = ctx.Err()
	}
	if err != nil {
		destroy(outputs)
		return nil, cache{}, err
	}
	defer outputs[0].Destroy()
	scores := slices.Clone(outputs[0].(*ort.Tensor[float32]).GetData())
	return scores, cache{outputs[1:], int(m + n)}, nil
}

func tensor[T ort.TensorData](shape ort.Shape, values []T) ort.Value {
	value, err := ort.NewTensor(shape, values)
	if err != nil {
		return nil
	}
	return value
}

func destroy(values []ort.Value) {
	for _, value := range values {
		if value != nil {
			_ = value.Destroy()
		}
	}
}

func (g *Graph) token(r rune) int64 {
	if id, ok := g.vocab[r]; ok {
		return id
	}
	return g.info.UNK
}

func (g *Graph) setContext(ctx context.Context, text string, limit int) (bool, error) {
	limit = min(limit, g.info.ContextSize)
	text = strings.ToValidUTF8(text, "�")
	start := len(text)
	for i := 0; i < limit && start > 0; i++ {
		_, width := utf8.DecodeLastRuneInString(text[:start])
		start -= width
	}
	history := make([]int64, 1, limit+1)
	history[0] = g.info.BOS
	for _, r := range text[start:] {
		history = append(history, g.token(r))
	}
	if slices.Equal(history, g.history) {
		return true, nil
	}
	cachedNodes := 0
	previous := cache{}
	if g.context.nodes > 0 && len(g.history) < len(history) && slices.Equal(g.history, history[:len(g.history)]) {
		previous = g.context
		cachedNodes = len(g.history)
	} else {
		g.context.clear()
	}
	g.step.clear()
	clear(g.index)
	columns := len(history)
	n := columns - cachedNodes
	in := stepInput{nodes: history[cachedNodes:], positions: make([]int64, n), visible: make([]bool, n*columns),
		candidates: []int64{g.info.BOS}, steps: []int64{0}, lengths: []int64{1}, width: 1}
	for i := range in.nodes {
		in.positions[i] = int64(cachedNodes + i)
		for j := 0; j <= cachedNodes+i; j++ {
			in.visible[i*columns+j] = true
		}
	}
	_, next, err := g.run(ctx, previous, in)
	g.context.clear()
	g.history = nil
	if err != nil {
		return false, err
	}
	g.context, g.history, g.index = next, history, make(map[prefix]int)
	return cachedNodes > 0, nil
}

type GraphStats struct {
	InferenceMS  float64 `json:"inference_ms"`
	PreprocessMS float64 `json:"preprocessing_ms"`
	ContextHit   bool    `json:"context_cache_hit"`
	PrefixHits   int     `json:"prefix_hits"`
	PrefixMisses int     `json:"prefix_misses"`
}

// Score implements the upstream lm_step contract. Each row predicts its first
// character from the context and the rest from its ancestors in the prefix trie.
func (g *Graph) Score(ctx context.Context, before string, limit int, words []string) ([]float32, GraphStats, error) {
	var stats GraphStats
	if len(words) == 0 {
		return nil, stats, nil
	}
	begin := time.Now()
	hit, err := g.setContext(ctx, before, limit)
	stats.ContextHit = hit
	if err != nil {
		return nil, stats, err
	}
	stats.InferenceMS = milliseconds(time.Since(begin))
	if g.step.nodes-g.context.nodes > 256 {
		g.step.clear()
		clear(g.index)
	}
	width := 0
	bodies := make([][]int64, len(words))
	for i, word := range words {
		for _, r := range word {
			if len(bodies[i]) >= int(g.info.Positions)-g.context.nodes {
				break
			}
			bodies[i] = append(bodies[i], g.token(r))
		}
		if len(bodies[i]) == 0 {
			return nil, stats, errors.New("empty_candidate")
		}
		width = max(width, len(bodies[i]))
	}
	scores := make([]float32, 0, len(words))
	for first := 0; first < len(bodies); {
		// Bound the dense attention mask for extremely long candidate lists.
		last, length := first, 0
		for last < len(bodies) && (last == first || length+len(bodies[last]) <= 384) {
			length += len(bodies[last])
			last++
		}
		values, next, err := g.scoreBatch(ctx, bodies[first:last], width, &stats)
		if err != nil {
			g.Clear()
			return nil, stats, err
		}
		g.step.clear()
		g.step = next
		scores = append(scores, values...)
		first = last
		if g.step.nodes-g.context.nodes > 640 {
			g.step.clear()
			clear(g.index)
		}
	}
	for _, score := range scores {
		if math.IsNaN(float64(score)) || math.IsInf(float64(score), 0) {
			g.Clear()
			return nil, stats, errors.New("invalid_model_score")
		}
	}
	return scores, stats, nil
}

func (g *Graph) scoreBatch(ctx context.Context, bodies [][]int64, width int, stats *GraphStats) ([]float32, cache, error) {
	t := time.Now()
	previous := g.step
	if previous.nodes == 0 {
		previous = g.context
	}
	in := stepInput{width: width, candidates: make([]int64, len(bodies)*width),
		steps: make([]int64, len(bodies)*width), lengths: make([]int64, len(bodies))}
	var parents []int
	for row, body := range bodies {
		in.lengths[row] = int64(len(body))
		copy(in.candidates[row*width:], body)
		parent := g.context.nodes - 1
		in.steps[row*width] = int64(parent)
		for depth, token := range body[:len(body)-1] {
			key := prefix{parent, int(token)}
			index, ok := g.index[key]
			if !ok {
				index = previous.nodes + len(in.nodes)
				g.index[key] = index
				in.nodes = append(in.nodes, token)
				in.positions = append(in.positions, int64(g.context.nodes+depth))
				parents = append(parents, parent)
				stats.PrefixMisses++
			} else {
				stats.PrefixHits++
			}
			parent = index
			in.steps[row*width+depth+1] = int64(index)
		}
	}
	columns := previous.nodes + len(in.nodes)
	in.visible = make([]bool, len(in.nodes)*columns)
	// Existing ancestors need to be followed even when their tensors are cached.
	ancestor := make([]int, columns)
	for key, index := range g.index {
		ancestor[index] = key.parent
	}
	for i := range parents {
		row := in.visible[i*columns : (i+1)*columns]
		for j := 0; j < g.context.nodes; j++ {
			row[j] = true
		}
		for at := previous.nodes + i; at >= g.context.nodes; at = ancestor[at] {
			row[at] = true
		}
	}
	stats.PreprocessMS += milliseconds(time.Since(t))
	t = time.Now()
	scores, next, err := g.run(ctx, previous, in)
	stats.InferenceMS += milliseconds(time.Since(t))
	return scores, next, err
}

func milliseconds(d time.Duration) float64 { return float64(d) / float64(time.Millisecond) }
