package localrank

import (
	"bufio"
	"context"
	"encoding/json"
	"os"
	"path/filepath"
	"slices"
	"time"
	"unicode/utf8"
)

type Accuracy struct {
	Top1 float64 `json:"top1"`
	Top3 float64 `json:"top3"`
	Top5 float64 `json:"top5"`
	MRR  float64 `json:"mrr"`
}

func (a *Accuracy) add(rank int) {
	if rank <= 0 {
		return
	}
	if rank == 1 {
		a.Top1++
	}
	if rank <= 3 {
		a.Top3++
	}
	if rank <= 5 {
		a.Top5++
	}
	a.MRR += 1 / float64(rank)
}

func (a *Accuracy) normalize(n int) {
	denominator := float64(max(1, n))
	a.Top1 /= denominator
	a.Top3 /= denominator
	a.Top5 /= denominator
	a.MRR /= denominator
}

type Evaluation struct {
	Setup
	Samples   int       `json:"samples"`
	Scored    int       `json:"scored"`
	PoolOrder Accuracy  `json:"source_pool_order"`
	Reranked  Accuracy  `json:"neural_ranked"`
	Recall    float64   `json:"pool_recall"`
	Latency   Quantiles `json:"scoring_latency"`
}

// EvaluatePool scores the upstream held-out candidate pool from an empty cache
// for each case. The caller supplies data separately, and no test text is emitted.
func EvaluatePool(ctx context.Context, root, dataset string, setup Setup) (Evaluation, error) {
	report := Evaluation{Setup: setup}
	file, err := os.Open(dataset)
	if err != nil {
		return report, err
	}
	defer file.Close()
	g, err := OpenGraph(filepath.Join(root, setup.Model), setup.Model, setup.Provider, setup.Threads)
	if err != nil {
		return report, err
	}
	defer g.Close()
	var times []float64
	read := bufio.NewScanner(file)
	read.Buffer(make([]byte, 8192), 1<<20)
	for read.Scan() {
		var sample struct {
			Gold, Context string
			Candidates    []string
		}
		if err = json.Unmarshal(read.Bytes(), &sample); err != nil {
			return report, err
		}
		report.Samples++
		gold := slices.Index(sample.Candidates, sample.Gold)
		if gold >= 0 {
			report.Recall++
		}
		report.PoolOrder.add(gold + 1)
		if len(sample.Candidates) == 0 {
			continue
		}
		longest := 0
		for _, word := range sample.Candidates {
			longest = max(longest, utf8.RuneCountInString(word))
		}
		window := max(0, g.info.ContextSize+16-longest-1)
		show := g.info.ContextSize
		if utf8.RuneCountInString(sample.Context) > window {
			show = min(show, window/16*16)
		}
		g.Clear()
		start := time.Now()
		values, _, err := g.Score(ctx, sample.Context, show, sample.Candidates)
		if err != nil {
			return report, err
		}
		times = append(times, milliseconds(time.Since(start)))
		report.Scored++
		if gold < 0 {
			continue
		}
		rank := 1
		for i, value := range values {
			if value > values[gold] || value == values[gold] && i < gold {
				rank++
			}
		}
		report.Reranked.add(rank)
	}
	report.PoolOrder.normalize(report.Samples)
	report.Reranked.normalize(report.Samples)
	report.Recall /= float64(max(1, report.Samples))
	report.Latency = quantiles(times)
	return report, read.Err()
}
