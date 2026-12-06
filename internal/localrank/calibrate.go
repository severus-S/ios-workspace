package localrank

import (
	"context"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"time"
	"unicode/utf8"

	"grayime/internal/config"
)

type Setup struct {
	Model    string `json:"model"`
	Provider string `json:"provider"`
	Threads  int    `json:"threads"`
}

type Quantiles struct {
	P50 float64 `json:"p50_ms"`
	P95 float64 `json:"p95_ms"`
	P99 float64 `json:"p99_ms"`
}

type Trial struct {
	Setup
	Pool    int `json:"pool"`
	Samples int `json:"samples"`
	Quantiles
	Inference                             Quantiles `json:"inference"`
	LoadMS                                float64   `json:"load_ms"`
	ColdMS                                float64   `json:"cold_ms"`
	WorkingSet                            uint64    `json:"process_working_set_bytes,omitempty"`
	CPUPercent                            float64   `json:"process_cpu_percent_of_one_core,omitempty"`
	CacheRate                             float64   `json:"context_cache_hit_rate"`
	Coverage                              float64   `json:"coverage"`
	Top1, Top3, Top5, MRR, Recall         float64
	RimeTop1, RimeTop3, RimeTop5, RimeMRR float64
	Unavailable                           string `json:"unavailable,omitempty"`
}

type Calibration struct {
	Fingerprint string    `json:"fingerprint"`
	Time        time.Time `json:"time"`
	Best        Setup     `json:"best"`
	Trials      []Trial   `json:"trials"`
}

func quantiles(samples []float64) Quantiles {
	if len(samples) == 0 {
		return Quantiles{}
	}
	values := slices.Clone(samples)
	slices.Sort(values)
	pick := func(p int) float64 { return values[(len(values)*p+99)/100-1] }
	return Quantiles{pick(50), pick(95), pick(99)}
}

func fingerprint(root string) string {
	result := runtime.GOARCH + "|" + os.Getenv("PROCESSOR_IDENTIFIER") + "|" + Releases()["25M"].Revision + "|" + Releases()["8M"].Revision
	for _, name := range []string{"onnxruntime.dll", "onnxruntime_providers_cuda.dll"} {
		if f, err := os.Stat(filepath.Join(root, "runtime", name)); err == nil {
			result += "|" + f.ModTime().UTC().Format(time.RFC3339)
		}
	}
	return result
}

func openSetup(root string, setup Setup) (*Graph, Setup, string) {
	graph, err := OpenGraph(filepath.Join(root, setup.Model), setup.Model, setup.Provider, setup.Threads)
	if err == nil {
		return graph, setup, ""
	}
	reason := err.Error()
	if setup.Provider == CUDA {
		setup.Provider = CPU
		graph, err = OpenGraph(filepath.Join(root, setup.Model), setup.Model, CPU, setup.Threads)
		if err == nil {
			return graph, setup, reason
		}
	}
	if setup.Model == "25M" {
		setup.Model = "8M"
		graph, err = OpenGraph(filepath.Join(root, setup.Model), setup.Model, setup.Provider, setup.Threads)
		if err == nil {
			return graph, setup, reason
		}
	}
	return nil, setup, reason
}

func resolveSetup(opts config.LocalRanking, calibration *Calibration) Setup {
	result := Setup{"8M", CPU, 2}
	if opts.Model != "auto" {
		result.Model = opts.Model
	}
	if opts.Device == "cuda" {
		result.Provider = CUDA
	}
	if opts.Threads != 0 {
		result.Threads = opts.Threads
	}
	if chosen := bestTrial(calibration, opts); chosen.Model != "" {
		return chosen.Setup
	}
	return result
}

func bestCPU(calibration *Calibration, opts config.LocalRanking) Trial {
	opts.Device = "cpu"
	return bestTrial(calibration, opts)
}

func bestTrial(calibration *Calibration, opts config.LocalRanking) Trial {
	var eligible []Trial
	if calibration == nil {
		return Trial{}
	}
	accuracy := 0.0
	for _, trial := range calibration.Trials {
		if trial.Pool != opts.Pool || trial.Unavailable != "" || trial.Samples == 0 || trial.Coverage < 1 ||
			opts.Model != "auto" && opts.Model != trial.Model ||
			opts.Device == "cpu" && trial.Provider != CPU || opts.Device == "cuda" && trial.Provider != CUDA ||
			opts.Threads != 0 && opts.Threads != trial.Threads {
			continue
		}
		eligible = append(eligible, trial)
		accuracy = max(accuracy, trial.Top1)
	}
	var best Trial
	for _, trial := range eligible {
		if trial.Top1 < accuracy-0.04 || trial.P95 > float64(opts.BudgetMS) {
			continue
		}
		if best.Model == "" || trial.P95 < best.P95 || trial.P95 == best.P95 && trial.MRR > best.MRR {
			best = trial
		}
	}
	return best
}

type testCase struct {
	Context string
	Gold    string
	Choices string
}

// Fixed synthetic fixture for calibration. It is separate from learned feedback.
var calibrationCases = []testCase{
	{"你能不能先", "把", "吧 把 八 爸 拔 巴 罢 霸 疤 芭"},
	{"好", "吧", "把 吧 八 爸 拔 巴 罢 霸 疤 芭"},
	{"我打算去市场", "买", "卖 麦 迈 买 埋 脉"},
	{"他们只收购，从来不", "卖", "买 迈 麦 脉 卖 埋"},
	{"你现在正", "在", "再 在 仔 栽 载 宰 灾"},
	{"明天有机会我们", "再", "在 仔 载 再 灾 栽"},
	{"请帮我把这个", "东西", "东西 东溪 东西部 洞悉 动息 动洗"},
	{"我们需要仔细", "检查", "检察 建查 碱茶 剑察 检查 监察"},
	{"今天晚上的月亮", "真", "针 震 镇 阵 真 振 珍"},
	{"连接被拒绝，请重新填写", "用户名", "用互名 用户名 用户明 用户 友户名"},
	{"听到响声后我立刻打开", "窗户", "创互 窗户 创护 船户 窗"},
	{"送出邮件前记得添加", "附件", "复见 福建 复建 附件 负键"},
	{"更新驱动程序以后请", "重启电脑", "重新电脑 重启点脑 冲起电脑 重启电脑 重启 电"},
	{"晚饭之后我们一起去公园", "散步", "三步 散布 散步 三不"},
	{"明天早上八点之前必须把", "报告", "抱高 报告 报高 保镐"},
	{"她先把热水倒进杯子，再放入", "茶叶", "察验 茶叶 查验 茶业"},
}

func pool(caseData testCase, size int) []string {
	values := strings.Fields(caseData.Choices)
	seen := make(map[string]bool)
	for _, value := range values {
		seen[value] = true
	}
	if utf8.RuneCountInString(caseData.Gold) == 1 {
		for _, b := range "蛸癸棹枇饴玑俅笠樽酊扃陌芩蘅侑" {
			if len(values) >= min(22, size) {
				break
			}
			value := string(b)
			if !seen[value] {
				values = append(values, value)
				seen[value] = true
			}
		}
	}
	// Low-frequency synthetic distractors vary tree size without duplicating rows.
	for _, a := range "八巴霸拔沮铸鞠逆阀惧匝韧宰崎" {
		for _, b := range "蛸癸棹枇饴玑俅笠樽酊扃陌芩蘅侑" {
			if len(values) >= size {
				return values
			}
			value := string([]rune{a, b})
			if !seen[value] {
				values = append(values, value)
				seen[value] = true
			}
		}
	}
	return values
}

// Calibrate measures in-process scoring, not the TSF-to-window end-to-end path.
func Calibrate(ctx context.Context, root string, repeats int) Calibration {
	report := Calibration{Fingerprint: fingerprint(root), Time: time.Now()}
	for _, model := range []string{"25M", "8M"} {
		for _, setup := range []Setup{{model, CPU, 1}, {model, CPU, 2}, {model, CPU, 4}, {model, CPU, 8}, {model, CUDA, 1}} {
			if ctx.Err() != nil {
				return report
			}
			start := time.Now()
			g, err := OpenGraph(filepath.Join(root, model), model, setup.Provider, setup.Threads)
			if err != nil {
				for _, size := range []int{32, 64, 128} {
					report.Trials = append(report.Trials, Trial{Setup: setup, Pool: size, Unavailable: err.Error()})
				}
				continue
			}
			load := milliseconds(time.Since(start))
			for _, size := range []int{32, 64, 128} {
				trial := measure(ctx, g, setup, size, repeats)
				trial.LoadMS = load
				report.Trials = append(report.Trials, trial)
			}
			g.Close()
		}
	}
	report.Best = bestTrial(&report, (config.LocalRanking{}).Resolved()).Setup
	return report
}

func measure(ctx context.Context, g *Graph, setup Setup, size, repeats int) Trial {
	trial := Trial{Setup: setup, Pool: size}
	fixtures := make([][]string, len(calibrationCases))
	for i, value := range calibrationCases {
		fixtures[i] = pool(value, size)
	}
	g.Clear()
	start := time.Now()
	if _, _, err := g.Score(ctx, calibrationCases[0].Context, 48, fixtures[0]); err != nil {
		trial.Unavailable = err.Error()
		return trial
	}
	trial.ColdMS = milliseconds(time.Since(start))
	for i := range 4 {
		if _, _, err := g.Score(ctx, calibrationCases[i].Context, 48, fixtures[i]); err != nil {
			trial.Unavailable = err.Error()
			return trial
		}
	}
	var wall, inference []float64
	hits, scored := 0, 0
	begin := time.Now()
	_, cpuStart := resourceSnapshot()
	for i := range repeats {
		index := i / 2 % len(calibrationCases)
		data := calibrationCases[index]
		contextText := data.Context
		if index%2 == 1 {
			contextText = strings.Repeat("今天我们讨论工作和接下来的安排。", 4) + contextText
		}
		words := fixtures[index]
		t := time.Now()
		values, stats, err := g.Score(ctx, contextText, 48, words)
		if err != nil {
			trial.Unavailable = err.Error()
			return trial
		}
		wall = append(wall, milliseconds(time.Since(t)))
		inference = append(inference, stats.InferenceMS)
		if stats.ContextHit {
			hits++
		}
		scored += len(values)
		if i%2 == 1 {
			continue
		}
		trial.Samples++
		gold := slices.Index(words, data.Gold)
		if gold < 0 {
			continue
		}
		rank := 1
		for n, value := range values {
			if value > values[gold] || value == values[gold] && n < gold {
				rank++
			}
		}
		trial.Recall++
		if rank == 1 {
			trial.Top1++
		}
		if rank <= 3 {
			trial.Top3++
		}
		if rank <= 5 {
			trial.Top5++
		}
		trial.MRR += 1 / float64(rank)
		if gold == 0 {
			trial.RimeTop1++
		}
		if gold < 3 {
			trial.RimeTop3++
		}
		if gold < 5 {
			trial.RimeTop5++
		}
		trial.RimeMRR += 1 / float64(gold+1)
	}
	n := float64(trial.Samples)
	trial.Top1, trial.Top3, trial.Top5, trial.MRR, trial.Recall = trial.Top1/n, trial.Top3/n, trial.Top5/n, trial.MRR/n, trial.Recall/n
	trial.RimeTop1, trial.RimeTop3, trial.RimeTop5, trial.RimeMRR = trial.RimeTop1/n, trial.RimeTop3/n, trial.RimeTop5/n, trial.RimeMRR/n
	trial.Quantiles, trial.Inference = quantiles(wall), quantiles(inference)
	trial.CacheRate, trial.Coverage = float64(hits)/float64(repeats), float64(scored)/float64(size*repeats)
	memory, cpu := resourceSnapshot()
	trial.WorkingSet, trial.CPUPercent = memory, 100*float64(cpu-cpuStart)/float64(time.Since(begin))
	return trial
}
