package localrank

import (
	"context"
	"encoding/json"
	"errors"
	"math"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"sync"
	"sync/atomic"
	"time"

	"grayime/internal/config"
)

type Candidate struct {
	ID    int    `json:"id"`
	Text  string `json:"text"`
	Start int    `json:"start"`
	End   int    `json:"end"`
	Type  string `json:"type"`
}

type Input struct {
	Composition string      `json:"composition"`
	Before      string      `json:"before,omitempty"`
	After       string      `json:"after,omitempty"`
	App         string      `json:"app,omitempty"`
	Trusted     bool        `json:"trusted"`
	Scope       string      `json:"scope"`
	Candidates  []Candidate `json:"candidates"`
}

type Result struct {
	Order   []int   `json:"order,omitempty"`
	Receipt string  `json:"receipt,omitempty"`
	Metrics Metrics `json:"metrics"`
	Error   string  `json:"error,omitempty"`
}

type Metrics struct {
	GraphStats
	Model        string         `json:"model_name,omitempty"`
	Revision     string         `json:"model_version,omitempty"`
	Provider     string         `json:"execution_provider,omitempty"`
	ModelSize    int64          `json:"model_size,omitempty"`
	Loaded       bool           `json:"model_loaded"`
	Threads      int            `json:"cpu_threads"`
	Generated    int            `json:"candidates_generated"`
	Scored       int            `json:"candidates_scored"`
	Coverage     float64        `json:"ranking_coverage"`
	QueueMS      float64        `json:"queue_wait_ms"`
	PersonalMS   float64        `json:"personalization_ms"`
	SortMS       float64        `json:"sorting_ms"`
	TotalMS      float64        `json:"helper_total_ms"`
	Latency      Quantiles      `json:"helper_latency"`
	CacheHitRate float64        `json:"cache_hit_rate"`
	Errors       uint64         `json:"inference_errors"`
	Discarded    uint64         `json:"cancelled_tasks"`
	Switches     uint64         `json:"backend_switch_count"`
	SwitchReason string         `json:"last_backend_switch_reason,omitempty"`
	Unavailable  string         `json:"requested_backend_unavailable,omitempty"`
	WorkingSet   uint64         `json:"process_working_set_bytes,omitempty"`
	CPUPercent   float64        `json:"process_cpu_percent_of_one_core,omitempty"`
	Training     TrainingStatus `json:"learning"`
}

type TrainingStatus struct {
	Enabled      bool      `json:"learning_enabled"`
	Samples      uint64    `json:"training_samples"`
	Updates      uint64    `json:"model_updates"`
	Pending      int       `json:"pending_training_samples"`
	Version      int       `json:"personalization_version"`
	Last         time.Time `json:"last_training_time"`
	DurationMS   float64   `json:"training_duration_ms"`
	Size         int64     `json:"personal_model_size"`
	First        *float64  `json:"first_candidate_selection_rate"`
	Corrections  *float64  `json:"correction_rate"`
	StorageError bool      `json:"storage_error"`
}

type Feedback struct {
	Receipt  string `json:"receipt"`
	Chosen   int    `json:"chosen"`
	Skipped  []int  `json:"skipped,omitempty"`
	Implicit bool   `json:"implicit"`
}

type inferenceJob struct {
	ctx    context.Context
	cancel context.CancelFunc
	queued time.Time
	input  Input
	done   chan Result
}

type trainingTicket struct {
	expires time.Time
	rows    map[int][]feature
	order   []int
	app     string
}

type profileCommand struct {
	kind  string
	path  string
	reply chan error
}

// Ranker uses one inference worker, one replaceable pending request and a
// separate low-volume learning worker. Neither worker touches Rime.
type Ranker struct {
	root, data  string
	options     func() (string, config.LocalRanking)
	mu          sync.Mutex
	pending     *inferenceJob
	active      context.CancelFunc
	wake        chan struct{}
	calibrate   chan struct{}
	results     atomic.Pointer[Calibration]
	calibrating atomic.Bool
	discarded   atomic.Uint64
	metrics     atomic.Pointer[Metrics]
	trainState  atomic.Pointer[TrainingStatus]
	ticketsMu   sync.Mutex
	tickets     map[string]trainingTicket
	nextTicket  uint64
	feedback    chan Feedback
	commands    chan profileCommand
	profile     *personal
	weights     atomic.Pointer[profile]
}

func New(ctx context.Context, root, data string, options func() (string, config.LocalRanking), seal, open protection) *Ranker {
	r := &Ranker{root: root, data: data, options: options, wake: make(chan struct{}, 1), calibrate: make(chan struct{}, 1),
		profile: openPersonal(data, seal, open), feedback: make(chan Feedback, 32), commands: make(chan profileCommand),
		tickets: make(map[string]trainingTicket)}
	r.publishWeights()
	if b, err := boundedFile(r.calibrationFile(), 1<<20); err == nil {
		var saved Calibration
		if json.Unmarshal(b, &saved) == nil && saved.Fingerprint == fingerprint(root) && saved.Best.Model != "" {
			r.results.Store(&saved)
		}
	}
	go r.train(ctx)
	go r.run(ctx)
	return r
}

func (r *Ranker) Status() Metrics {
	var result Metrics
	if value := r.metrics.Load(); value != nil {
		result = *value
	}
	if status := r.trainState.Load(); status != nil {
		result.Training = *status
	}
	result.Training.Pending = len(r.feedback)
	return result
}

func (r *Ranker) Calibration() *Calibration { return r.results.Load() }

func (r *Ranker) Recalibrate() {
	select {
	case r.calibrate <- struct{}{}:
	default:
	}
}

func (r *Ranker) Rank(ctx context.Context, input Input) Result {
	if len(input.Candidates) == 0 {
		return Result{Error: "no_eligible_candidates", Metrics: r.Status()}
	}
	if input.Scope == "protected" || sensitive(input.Before) || sensitive(input.After) || sensitive(input.Composition) {
		return Result{Error: "protected_scope", Metrics: r.Status()}
	}
	ctx, cancel := context.WithCancel(ctx)
	defer cancel()
	job := &inferenceJob{ctx: ctx, cancel: cancel, queued: time.Now(), input: input, done: make(chan Result, 1)}
	r.mu.Lock()
	if r.pending != nil {
		r.pending.cancel()
		r.discarded.Add(1)
	}
	if r.active != nil {
		r.active()
	}
	r.pending = job
	r.mu.Unlock()
	select {
	case r.wake <- struct{}{}:
	default:
	}
	select {
	case value := <-job.done:
		return value
	case <-ctx.Done():
		return Result{Error: "ranking_cancelled", Metrics: r.Status()}
	}
}

func (r *Ranker) run(ctx context.Context) {
	library := filepath.Join(r.root, "runtime", "onnxruntime.dll")
	if err := InitRuntime(library); err != nil {
		r.metrics.Store(&Metrics{Unavailable: "onnxruntime_unavailable"})
		for {
			select {
			case <-ctx.Done():
				return
			case <-r.wake:
				r.mu.Lock()
				job := r.pending
				r.pending = nil
				r.mu.Unlock()
				if job != nil {
					job.done <- Result{Error: "onnxruntime_unavailable", Metrics: r.Status()}
				}
			}
		}
	}
	var graph *Graph
	defer func() {
		if graph != nil {
			graph.Close()
		}
	}()
	var current, requested Setup
	var totals, recent []float64
	var hits, calls int
	report := Metrics{}
	load := func(force bool) {
		mode, opts := r.options()
		if mode != "local" {
			return
		}
		setup := resolveSetup(opts, r.results.Load())
		if (graph != nil || report.Unavailable != "") && setup == requested && !force {
			return
		}
		requested = setup
		next, actual, reason := openSetup(r.root, setup)
		if next != nil {
			if graph != nil {
				graph.Close()
				if current != actual {
					report.Switches++
					report.SwitchReason = "configuration_or_calibration"
					totals, hits, calls = nil, 0, 0
				}
			}
			graph, current = next, actual
			report.Loaded, report.Model, report.Revision, report.Provider, report.Threads, report.ModelSize =
				true, graph.Name, graph.Revision, graph.Provider, current.Threads, graph.Size
		}
		report.Unavailable = reason
		snapshot := report
		r.metrics.Store(&snapshot)
	}
	load(false)
	initialMode, _ := r.options()
	needsCalibration := r.results.Load() == nil
	if needsCalibration && initialMode == "local" {
		needsCalibration = false
		r.Recalibrate()
	}
	ticker := time.NewTicker(5 * time.Second)
	defer ticker.Stop()
	lastSwitch := time.Now()
	resourceTime := lastSwitch
	_, resourceCPU := resourceSnapshot()
	latencyViolations := 0
	for {
		select {
		case <-ctx.Done():
			return
		case <-ticker.C:
			load(false)
			if mode, _ := r.options(); needsCalibration && mode == "local" {
				needsCalibration = false
				r.Recalibrate()
			}
			now := time.Now()
			memory, cpu := resourceSnapshot()
			report.WorkingSet = memory
			report.CPUPercent = 100 * float64(cpu-resourceCPU) / float64(now.Sub(resourceTime))
			resourceTime, resourceCPU = now, cpu
			snapshot := report
			r.metrics.Store(&snapshot)
		case <-r.calibrate:
			if !r.calibrating.CompareAndSwap(false, true) {
				continue
			}
			go func() {
				defer r.calibrating.Store(false)
				defer backgroundThread()()
				report := Calibrate(ctx, r.root, 32)
				if report.Best.Model == "" {
					return
				}
				if b, err := json.MarshalIndent(report, "", "  "); err == nil {
					_ = atomicFile(r.calibrationFile(), b)
				}
				r.results.Store(&report)
			}()
		case <-r.wake:
			r.mu.Lock()
			job := r.pending
			r.pending = nil
			if job != nil {
				r.active = job.cancel
			}
			r.mu.Unlock()
			if job == nil {
				continue
			}
			mode, opts := r.options()
			report.Generated, report.Scored, report.Coverage = len(job.input.Candidates), 0, 0
			report.GraphStats, report.PersonalMS, report.SortMS = GraphStats{}, 0, 0
			report.QueueMS = milliseconds(time.Since(job.queued))
			var result Result
			switch {
			case job.ctx.Err() != nil:
				result.Error = "ranking_cancelled"
			case mode != "local":
				result.Error = "local_ranking_disabled"
			case graph == nil:
				result.Error = "model_unavailable"
			default:
				result = r.rank(graph, job, opts, &report)
			}
			r.mu.Lock()
			r.active = nil
			r.mu.Unlock()
			report.Discarded = r.discarded.Load()
			report.TotalMS = milliseconds(time.Since(job.queued))
			if result.Error == "" {
				totals = append(totals, report.TotalMS)
				if len(totals) > 120 {
					totals = totals[1:]
				}
				report.Latency = quantiles(totals)
				calls++
				if report.ContextHit {
					hits++
				}
				report.CacheHitRate = float64(hits) / float64(calls)
			}
			if result.Error == "inference_failed" {
				report.Errors++
			}
			result.Metrics = report
			snapshot := report
			r.metrics.Store(&snapshot)
			job.done <- result
			// While a CUDA configuration is active, measure the successful calls
			// and the missed deadlines before switching to a calibrated CPU.
			if result.Error == "" {
				recent = append(recent, report.TotalMS)
				if len(recent) > 24 {
					recent = recent[1:]
				}
				latencyViolations = 0
			} else if result.Error == "inference_failed" || errors.Is(job.ctx.Err(), context.DeadlineExceeded) {
				latencyViolations++
			}
			if graph != nil && current.Provider == CUDA && (opts.Device == "auto" && !opts.DisableDynamic || result.Error == "inference_failed") &&
				(time.Since(lastSwitch) > 30*time.Second || result.Error == "inference_failed") {
				if alternate := bestCPU(r.results.Load(), opts); alternate.Model != "" &&
					(latencyViolations >= 4 || result.Error == "inference_failed" || len(recent) >= 12 && quantiles(recent).P95 > alternate.P95*1.35) {
					next, actual, _ := openSetup(r.root, alternate.Setup)
					if next != nil {
						graph.Close()
						graph, current = next, actual
						report.Model, report.Provider, report.Revision, report.ModelSize, report.Threads = next.Name, next.Provider, next.Revision, next.Size, actual.Threads
						report.Switches++
						report.SwitchReason = "cuda_latency_or_inference_failure"
						lastSwitch, recent, totals, latencyViolations = time.Now(), nil, nil, 0
					}
				}
			}
		}
	}
}

func (r *Ranker) rank(graph *Graph, job *inferenceJob, opts config.LocalRanking, report *Metrics) Result {
	input := job.input
	words := make([]string, len(input.Candidates))
	compositionStart := len(input.Composition)
	for _, candidate := range input.Candidates {
		compositionStart = min(compositionStart, candidate.Start)
	}
	for i, candidate := range input.Candidates {
		words[i] = candidate.Text
	}
	scores, stats, err := graph.Score(job.ctx, input.Before, opts.ContextChars, words)
	report.GraphStats = stats
	if err != nil || len(scores) != len(words) {
		if job.ctx.Err() != nil {
			return Result{Error: "ranking_cancelled"}
		}
		return Result{Error: "inference_failed"}
	}
	report.Scored, report.Coverage = len(scores), 1
	start := time.Now()
	profile := r.weights.Load()
	p := personal{data: *profile}
	mean, variance := 0.0, 0.0
	for _, score := range scores {
		mean += float64(score) / float64(len(scores))
	}
	for _, score := range scores {
		diff := float64(score) - mean
		variance += diff * diff / float64(len(scores))
	}
	scale := max(0.8, math.Sqrt(variance))
	final := make([]float64, len(scores))
	order := make([]int, len(scores))
	canLearn := input.Trusted && !opts.PauseLearning && !excluded(input.App, opts.ExcludedApps)
	ticket := trainingTicket{expires: start.Add(2 * time.Minute), rows: make(map[int][]feature), app: input.App}
	scene := ""
	if opts.SceneLearning {
		scene = input.App
	}
	today := day(start)
	for i, candidate := range input.Candidates {
		order[i] = i
		safe := !sensitive(candidate.Text)
		features := p.features(input.Composition, input.Before, input.After, scene, candidate.Text)
		learned := 0.0
		if safe && input.Trusted && !excluded(input.App, opts.ExcludedApps) {
			learned = p.score(features, today, opts.RetentionDays) * float64(opts.Strength) / 50
		}
		if canLearn && safe {
			ticket.rows[candidate.ID] = features
		}
		coverage := float64(candidate.End-candidate.Start) / float64(len(input.Composition)-compositionStart)
		match := 0.0
		switch candidate.Type {
		case "completion":
			match = -0.15
		case "correction":
			match = -0.25
		}
		final[i] = max(-4, min(4, (float64(scores[i])-mean)/scale)) + learned + 1.1*coverage + match
	}
	report.PersonalMS = milliseconds(time.Since(start))
	start = time.Now()
	slices.SortStableFunc(order, func(i, j int) int {
		if final[i] > final[j] {
			return -1
		}
		if final[i] < final[j] {
			return 1
		}
		return 0
	})
	for i, index := range order {
		order[i] = input.Candidates[index].ID
	}
	report.SortMS = milliseconds(time.Since(start))
	result := Result{Order: order}
	if canLearn && len(ticket.rows) > 0 && job.ctx.Err() == nil {
		ticket.order = order
		r.ticketsMu.Lock()
		r.nextTicket++
		result.Receipt = strconv.FormatUint(r.nextTicket, 36)
		for len(r.tickets) >= 24 {
			old := result.Receipt
			when := ticket.expires
			for id, value := range r.tickets {
				if !value.expires.After(when) {
					when, old = value.expires, id
				}
			}
			delete(r.tickets, old)
		}
		r.tickets[result.Receipt] = ticket
		r.ticketsMu.Unlock()
	}
	return result
}

func (r *Ranker) calibrationFile() string {
	return filepath.Join(r.data, "local-ai", "calibration.json")
}

func (r *Ranker) Feedback(value Feedback) {
	if len(value.Receipt) > 32 || len(value.Skipped) > 12 {
		return
	}
	select {
	case r.feedback <- value:
	default:
	}
}

func (r *Ranker) Profile(ctx context.Context, kind, path string) error {
	command := profileCommand{kind: kind, path: path, reply: make(chan error, 1)}
	select {
	case r.commands <- command:
	case <-ctx.Done():
		return ctx.Err()
	}
	select {
	case err := <-command.reply:
		return err
	case <-ctx.Done():
		return ctx.Err()
	}
}

func (r *Ranker) publishWeights() {
	value := r.profile.data
	value.Weights = make(map[uint64]weight, len(r.profile.data.Weights))
	for k, v := range r.profile.data.Weights {
		value.Weights[k] = v
	}
	r.weights.Store(&value)
}

func (r *Ranker) train(ctx context.Context) {
	defer backgroundThread()()
	ticker := time.NewTicker(5 * time.Second)
	defer ticker.Stop()
	status := TrainingStatus{}
	publish := func() {
		mode, opts := r.options()
		p := r.profile.data
		status.Enabled, status.Samples, status.Updates, status.Version, status.Last = mode == "local" && !opts.PauseLearning, p.Samples, p.Updates, p.Version, p.LastTraining
		status.First, status.Corrections = nil, nil
		if p.Samples > 0 {
			first, corrections := float64(p.First)/float64(p.Samples), float64(p.Corrections)/float64(p.Samples)
			status.First, status.Corrections = &first, &corrections
		}
		if f, err := os.Stat(r.profile.file); err == nil {
			status.Size = f.Size()
		} else {
			status.Size = 0
		}
		value := status
		r.trainState.Store(&value)
	}
	publish()
	for {
		select {
		case <-ctx.Done():
			_ = r.profile.save()
			return
		case <-ticker.C:
			_, opts := r.options()
			r.profile.prune(day(time.Now()), opts.RetentionDays, opts.MaxFeatures)
			if r.profile.dirty {
				r.publishWeights()
			}
			status.StorageError = r.profile.save() != nil
			publish()
		case feedback := <-r.feedback:
			now := time.Now()
			mode, opts := r.options()
			r.ticketsMu.Lock()
			ticket := r.tickets[feedback.Receipt]
			delete(r.tickets, feedback.Receipt)
			r.ticketsMu.Unlock()
			if mode != "local" || opts.PauseLearning || now.After(ticket.expires) || excluded(ticket.app, opts.ExcludedApps) {
				continue
			}
			chosen := slices.Index(ticket.order, feedback.Chosen)
			if chosen < 0 {
				continue
			}
			negatives := make([][]feature, 0, len(feedback.Skipped))
			seen := make(map[int]bool)
			for _, id := range feedback.Skipped {
				position := slices.Index(ticket.order, id)
				if position >= 0 && position < chosen && len(ticket.rows[id]) > 0 && !seen[id] {
					negatives = append(negatives, ticket.rows[id])
					seen[id] = true
				}
			}
			r.profile.train(ticket.rows[feedback.Chosen], negatives, feedback.Implicit && chosen == 0, now, opts.RetentionDays, opts.MaxFeatures)
			r.publishWeights()
			status.DurationMS = milliseconds(time.Since(now))
			publish()
		case command := <-r.commands:
			err := r.profileCommand(command)
			if err == nil {
				r.publishWeights()
			}
			publish()
			command.reply <- err
		}
	}
}

func (r *Ranker) profileCommand(command profileCommand) error {
	p := r.profile
	switch command.kind {
	case "personal_export":
		if command.path == "" {
			return errors.New("missing_profile_path")
		}
		data, err := json.Marshal(p.data)
		if err != nil {
			return err
		}
		sealed, err := p.seal(data)
		if err != nil {
			return err
		}
		// An export also remains decryptable only by the current Windows user.
		return atomicFile(command.path, sealed)
	case "personal_import", "personal_reset":
		before := p.data
		if command.kind == "personal_import" {
			value, err := p.read(command.path)
			if err != nil {
				return err
			}
			p.data = value
		} else {
			p.data = newProfile()
		}
		p.dirty = true
		if err := p.save(); err != nil {
			p.data = before
			return err
		}
		if command.kind == "personal_reset" {
			if err := os.Remove(p.file + ".previous"); err != nil && !errors.Is(err, os.ErrNotExist) {
				return err
			}
		}
		clear(p.seen)
		r.ticketsMu.Lock()
		clear(r.tickets)
		r.ticketsMu.Unlock()
		return nil
	}
	return errors.New("unknown_profile_action")
}
